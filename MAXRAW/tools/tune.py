#!/usr/bin/env python3
"""Temporary, reversible tuning of the selected lab interface and CPU policy."""
import argparse
import fcntl
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parent.parent
STATE = Path('/run/cs-turbo')
LOG = None

def say(message):
    print(message, flush=True)
    if LOG:
        print(message, file=LOG, flush=True)

def command(*args):
    return subprocess.run(args, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          timeout=8, env={**os.environ, 'LC_ALL':'C'})

def coalesce(text):
    d = {k:v for k,v in re.findall(r'^\s*(rx-usecs|tx-usecs):\s*(\d+)\s*$', text, re.M)}
    a = re.search(r'Adaptive RX:\s*(on|off|n/a)\s+TX:\s*(on|off|n/a)', text)
    if a:
        d.update({k:v for k,v in zip(('adaptive-rx','adaptive-tx'),a.groups()) if v!='n/a'})
    return d

def current_coalesce(iface):
    r=command('ethtool','-c',iface)
    if r.returncode: raise RuntimeError(r.stdout.strip())
    return coalesce(r.stdout)

def set_coalesce(iface, values):
    args = [v for k,x in values.items() for v in (k,x)]
    r=command('ethtool','-C',iface,*args)
    if r.returncode: say('ethtool change reported: '+r.stdout.strip())
    actual=current_coalesce(iface)
    return all(actual.get(k)==v for k,v in values.items())

def eee_state(iface):
    r=command('ethtool','--show-eee',iface)
    if r.returncode: return None
    status=re.search(r'^\s*EEE status:\s*(enabled|disabled)',r.stdout,re.M)
    lpi=re.search(r'^\s*Tx LPI:\s*(disabled|\d+\s*\(us\))\s*$',r.stdout,re.M)
    if not status or not lpi:return None
    value=lpi[1]
    return {'enabled':status[1]=='enabled','tx_lpi':value!='disabled','timer':int(value.split()[0]) if value!='disabled' else None}

def wait_link(iface,expected):
    path=Path('/sys/class/net')/iface
    for _ in range(60):
        try:
            if (path/'carrier').read_text().strip()=='1' and (path/'speed').read_text().strip()==expected:return True
        except OSError:pass
        time.sleep(.25)
    return False

def set_lpi(iface, enabled, timer=None):
    args=['ethtool','--set-eee',iface,'tx-lpi','on' if enabled else 'off']
    if enabled and timer is not None:args+=['tx-timer',str(timer)]
    r=command(*args)
    if r.returncode:say('EEE change reported: '+r.stdout.strip())
    return r.returncode==0

def policy_for(cpu):
    p=Path(f'/sys/devices/system/cpu/cpu{cpu}/cpufreq')
    try:
        gov=(p/'scaling_governor').resolve(strict=True)
        available=(gov.parent/'scaling_available_governors').read_text().split()
        if 'performance' in available: return gov
    except OSError: pass
    return None

def snapshot(iface,cpu):
    state={'iface':iface,'mac':(Path('/sys/class/net')/iface/'address').read_text().strip(), 'coalesce':{}, 'governor':None}
    if shutil.which('ethtool'):
        try:
            vals=current_coalesce(iface)
            if 'rx-usecs' in vals and 'tx-usecs' in vals: state['coalesce']=vals
            else: say('SKIP coalescing: original rx/tx values unavailable')
        except (RuntimeError,subprocess.TimeoutExpired) as e: say(f'SKIP coalescing: {e}')
    else: say('SKIP coalescing: ethtool not installed')
    if os.getenv('CS_LPI_OFF')=='1':
        try:
            eee=eee_state(iface)
            if eee and eee['enabled'] and eee['tx_lpi'] and eee['timer'] is not None:
                state['eee']=eee
                state['speed']=(Path('/sys/class/net')/iface/'speed').read_text().strip()
            else:say('SKIP LPI: already off or original settings unavailable')
        except (OSError,subprocess.TimeoutExpired) as e:say(f'SKIP LPI: {e}')
    gov=policy_for(cpu)
    if gov:
        state['governor']={'path':str(gov),'value':gov.read_text().strip()}
    else: say('SKIP CPU governor: performance unavailable')
    return state

def save(path,state):
    with path.open('x') as f:
        json.dump(state,f,indent=2);f.flush();os.fsync(f.fileno())

def apply(state):
    iface=state['iface']; old=state['coalesce']
    if state.get('eee'):
        if not set_lpi(iface,False) or not wait_link(iface,state['speed']):raise RuntimeError('LPI change failed or link did not recover')
        now=eee_state(iface)
        if not now or now['tx_lpi'] or not now['enabled']:raise RuntimeError('LPI settings not as expected')
        say('EEE TX LPI OFF (no explicit advertisement change)')
    if old:
        target={k:'off' if k.startswith('adaptive') else '0' for k in old}
        try: say('COALESCE '+('OK' if set_coalesce(iface,target) else 'NOT FULLY APPLIED')+' '+str(current_coalesce(iface)))
        except (OSError,RuntimeError,subprocess.TimeoutExpired) as e: say(f'COALESCE WARNING {e}')
    gov=state['governor']
    if gov:
        try:
            p=Path(gov['path']);p.write_text('performance\n');say('GOVERNOR '+p.read_text().strip())
        except OSError as e: say(f'GOVERNOR WARNING {e}')

def restore(state):
    ok=True; iface=state['iface']; old=state['coalesce']
    if state.get('eee'):
        try:
            if (Path('/sys/class/net')/iface/'address').read_text().strip()!=state['mac']:raise RuntimeError('interface MAC changed')
            prev=state['eee'];now=eee_state(iface)
            good=(now==prev or set_lpi(iface,True,prev['timer'])) and wait_link(iface,state['speed']) and eee_state(iface)==prev
            say('RESTORE EEE TX LPI '+('OK' if good else 'FAILED'));ok &= good
        except (OSError,RuntimeError,subprocess.TimeoutExpired) as e:say(f'RESTORE EEE FAILED {e}');ok=False
    if old:
        try:
            if (Path('/sys/class/net')/iface/'address').read_text().strip()!=state['mac']: raise RuntimeError('interface MAC changed')
            good=all(current_coalesce(iface).get(k)==v for k,v in old.items()) or set_coalesce(iface,old)
            say('RESTORE COALESCE '+('OK' if good else 'FAILED'));ok &= good
        except (OSError,RuntimeError,subprocess.TimeoutExpired) as e: say(f'RESTORE COALESCE FAILED {e}');ok=False
    gov=state['governor']
    if gov:
        try:
            p=Path(gov['path']);p.write_text(gov['value']+'\n');good=p.read_text().strip()==gov['value'];ok &=good;say('RESTORE GOVERNOR '+('OK' if good else 'FAILED'))
        except OSError as e: say(f'RESTORE GOVERNOR FAILED {e}');ok=False
    return ok

def info(iface):
    cpus=sorted(os.sched_getaffinity(0));say(f'AVAILABLE CPU {cpus}')
    for key in ('address','speed','duplex','carrier','mtu'):
        try: say(f'{key.upper()} {(Path("/sys/class/net")/iface/key).read_text().strip()}')
        except OSError as e: say(f'{key.upper()} unavailable: {e}')
    if shutil.which('ethtool'):
        for opt in ('-i','-c','--show-eee'):
            r=command('ethtool',opt,iface);say(r.stdout.strip())
    return cpus

def main():
    global LOG
    p=argparse.ArgumentParser();p.add_argument('action',choices=['status','restore','run']);p.add_argument('args',nargs='*');a=p.parse_args()
    iface=os.getenv('RAW_IFACE','enp1s0f0')
    if not re.fullmatch(r'[A-Za-z0-9_.:-]{1,15}',iface) or not (Path('/sys/class/net')/iface).exists(): p.error('invalid/missing interface')
    if a.action=='status':
        if a.args:p.error('status takes no arguments')
        info(iface);return 0
    if os.geteuid()!=0:p.error('use sudo')
    # Global host lock: CPU policies can be shared across interfaces.
    STATE.mkdir(mode=0o700,exist_ok=True)
    if STATE.is_symlink() or STATE.stat().st_uid!=0 or STATE.stat().st_mode&0o077: raise RuntimeError('unsafe state directory')
    with (STATE/'lock').open('a') as lock:
        try: fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
        except BlockingIOError: raise RuntimeError('another lab tuning session is active')
        path=STATE/'snapshot.json'
        if a.action=='restore':
            if a.args:p.error('restore takes no arguments')
            if not path.exists():say('No pending snapshot');return 0
            ok=restore(json.loads(path.read_text()))
            if ok:path.unlink()
            return 0 if ok else 1
        if path.exists():raise RuntimeError('previous snapshot remains; sudo bash tune.sh restore')
        if not 3<=len(a.args)<=5:p.error('run ID RUN SECONDS [sequential] [0|1]')
        id_,run,seconds=a.args[:3];mode=a.args[3] if len(a.args)>3 else 'sequential';bypass=a.args[4] if len(a.args)>4 else '0'
        if id_ not in ('1','2','3') or not re.fullmatch(r'[1-9][0-9]{0,9}',run) or int(run)>4294967295 or not re.fullmatch(r'[1-9][0-9]{0,2}',seconds) or int(seconds)>600 or mode != 'sequential' or bypass not in ('0','1'):p.error('invalid run parameters')
        if not (ROOT/'raw_timed').is_file():raise RuntimeError('make first')
        out=ROOT/'results'/f'raw_{run}';out.mkdir(parents=True,exist_ok=True)
        if any(out.glob(f'node{id_}.*')):raise RuntimeError('use a new run ID')
        LOG=(out/f'node{id_}.tune.log').open('x')
        cpus=info(iface);cpu=max(cpus)
        if os.getenv('CS_CPU') is not None:
            value=os.environ['CS_CPU']
            if not value.isdecimal() or int(value) not in cpus:raise RuntimeError('CS_CPU not available')
            cpu=int(value)
        try:
            speed=int((Path('/sys/class/net')/iface/'speed').read_text())
            if speed<1000:say(f'WARNING: {speed} Mb/s; 200 us cannot be assumed on this link')
            if os.getenv('CS_REQUIRE_GIGABIT')=='1' and speed<1000:raise RuntimeError('gigabit required by CS_REQUIRE_GIGABIT')
        except (OSError,ValueError) as e:
            if os.getenv('CS_REQUIRE_GIGABIT')=='1':raise RuntimeError('cannot confirm gigabit') from e
            say(f'WARNING speed unavailable: {e}')
        say(f'AUTO CPU {cpu}; mode={mode}; bypass={bypass}')
        if (Path('/sys/class/net')/iface/'carrier').read_text().strip()!='1':raise RuntimeError('no link')
        state=snapshot(iface,cpu);save(path,state);say('SAVED '+str(path));say(json.dumps(state))
        child=None;rc=1;interrupted=False
        def stop(signum,frame):
            nonlocal interrupted
            interrupted=True
            if child and child.poll() is None:
                try:child.send_signal(signal.SIGTERM)
                except ProcessLookupError:pass
        for sig in (signal.SIGINT,signal.SIGTERM,signal.SIGHUP):signal.signal(sig,stop)
        try:
            apply(state)
            if not interrupted:
                child=subprocess.Popen(['bash',str(ROOT/'run.sh'),id_,run,seconds,str(cpu),mode,bypass],cwd=ROOT,start_new_session=True)
                if interrupted: stop(signal.SIGTERM,None)
                rc=child.wait()
        finally:
            if child and child.poll() is None:
                child.send_signal(signal.SIGTERM)
                try:child.wait(timeout=5)
                except subprocess.TimeoutExpired:os.killpg(child.pid,signal.SIGKILL);child.wait()
            if restore(state):path.unlink();say('SETTINGS RESTORED')
            else:say('RESTORE INCOMPLETE: sudo bash tune.sh restore');rc=1
        return 130 if interrupted else (0 if rc==0 else 1)

if __name__=='__main__':
    try:sys.exit(main())
    except (OSError,RuntimeError,subprocess.TimeoutExpired) as e:say(f'ERROR {e}');sys.exit(1)
