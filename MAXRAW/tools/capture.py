#!/usr/bin/env python3
"""Capture raw_timed output and forward interruption without killing the log writer."""
import os, signal, subprocess, sys
from pathlib import Path
log, node, run, seconds, cpu, iface, size, order, bypass, ring = sys.argv[1:]
child = None
interrupted = False

def stop(signum, frame):
    global interrupted
    interrupted = True
    if child is not None and child.poll() is None:
        try: child.send_signal(signal.SIGTERM)
        except ProcessLookupError: pass

for sig in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
    signal.signal(sig, stop)
with open(log, 'x', buffering=1) as f:
    def say(s):
        print(s, end='', flush=True)
        f.write(s)
    say(f'RAW_PHYSICAL run={run} id={node} interface={iface} seconds={seconds} size={size} cpu={cpu} EtherType=0x88B6 order={order} bypass={bypass} rx_ring={ring}\n')
    say(f'MAXRAW_PROFILE {os.getenv("CS_PROFILE","manual")} | LPI_REQUEST {os.getenv("CS_LPI_OFF","0")}\n')
    for cmd in (['date','-Is'],['uname','-a'],['ethtool','-c',iface],['ethtool',iface],['ethtool','--show-eee',iface]):
        try:
            r=subprocess.run(cmd,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,timeout=5)
            say(r.stdout)
        except (OSError,subprocess.TimeoutExpired) as e: say(f'DIAGNOSTIC {e}\n')
    if interrupted: sys.exit(130)
    path=str(Path(log).with_suffix('.bin'))
    env={**os.environ,'CS_SECONDS':seconds,'CS_PROGRESS_SECONDS':'5'}
    child=subprocess.Popen(['./raw_timed','--id',node,'--nodes','3','--interface',iface,'--size',size,'--run',run,'--cpu',cpu,'--spin-batch','8','--idle-ms','180000','--output',path],stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,bufsize=1,env=env)
    if interrupted: child.send_signal(signal.SIGTERM)
    for line in child.stdout: say(line)
    rc=child.wait()
    sys.exit(130 if interrupted else rc if rc>=0 else 128-rc)
