#!/usr/bin/env python3
"""Check real causal events in local AF_UNIX processes, and simulate missing 3->1."""
import json, os, re, subprocess, tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def run(extra):
    p=subprocess.run(['bash','test_local.sh','sequential','1'],cwd=ROOT,env={**os.environ,**extra},text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,check=True)
    print(p.stdout,end='')
    m=re.search(r'^RESULTS: (.*)$',p.stdout,re.M)
    return json.loads((ROOT/m[1]/'summary.json').read_text())
with tempfile.TemporaryDirectory() as d:
    info=run({'STRICT_SIM_TRACE_DIR':d})
    assert info['all_valid']>0
    rows={i:[(int(a),b,int(c),int(e)) for a,b,c,e in (x.split() for x in (Path(d)/f'trace{i}.txt').read_text().splitlines())] for i in [1,2,3]}
    checked=0
    for seq in range(1,33):
        def event(node,kind,src):return [t for t,k,s,i in rows[node] if s==seq and i==src and k==kind]
        send=[event(i,'S',i) for i in [1,2,3]]
        if not all(send):continue
        assert send[0][0]<send[1][0]<send[2][0]
        assert event(2,'R',1)[0]<send[1][0]
        assert max(event(3,'R',1)[0],event(3,'R',2)[0])<send[2][0]
        if event(1,'R',3):
            assert send[2][0]<event(1,'R',3)[0];checked+=1
    assert checked>0
    print(f'STRICT TRACE PASS: {checked} complete cycles observed')
info=run({'STRICT_SIM_DROP_3_TO_1':'1'})
assert info['attempts']>0 and info['all_valid']==info['strict_pass']==info['goal_120_pass']==0
print('DROP TEST PASS: missing third block never counted as a valid cycle')
