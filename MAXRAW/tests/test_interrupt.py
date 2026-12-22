#!/usr/bin/env python3
import os, signal, subprocess, tempfile, time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='max-interrupt-') as tmp:
    p=Path(tmp); children=[]; logs=[]
    env={**os.environ,'FAST_SIM_DIR':tmp,'CS_SECONDS':'10','CS_EVIDENCE_MIB':'1','CS_ORDER':'sequential'}
    cpus=sorted(os.sched_getaffinity(0))
    try:
        for i in (3,2,1):
            path=p/f'node{i}.log';f=path.open('w');logs.append(f)
            cmd=[str(ROOT/'sim_timed'),'--nodes','3','--interface','sim','--size','1000','--run','1234','--id',str(i),'--cpu',str(cpus[(i-1)%len(cpus)]),'--output',str(p/f'node{i}.bin')]
            c=subprocess.Popen(cmd,stdout=f,stderr=subprocess.STDOUT,env=env);children.append(c)
            until=time.monotonic()+8
            while 'READY node' not in path.read_text():
                assert c.poll() is None and time.monotonic()<until,path.read_text()
                time.sleep(.025)
        time.sleep(.4);children[-1].send_signal(signal.SIGTERM)
        assert children[-1].wait(timeout=8)!=0
        for c in children[:-1]:assert c.wait(timeout=8)==0
        master=(p/'node1.log').read_text();assert 'INTERRUPTED' in master and 'DURATION_OK' not in master and 'incomplete timed protocol; evidence saved' in master
        assert (p/'node1.bin').stat().st_size>0
        assert all('STOP RECEIVED' in (p/f'node{i}.log').read_text() for i in (2,3))
        print('INTERRUPT PASS: master preserves partial evidence; followers receive STOP; never marks duration complete')
    finally:
        for c in children:
            if c.poll() is None:c.kill();c.wait()
        for f in logs:f.close()
