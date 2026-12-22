import sys, pathlib, csv, re, json
from contextlib import ExitStack
p=pathlib.Path(sys.argv[1]); n=int(sys.argv[2]); seconds=int(sys.argv[3]); logs=[(p/f'node{i}.log').read_text() for i in range(1,n+1)]
raw_flags=[bool(re.search(r'^RAW_PHYSICAL ',x,re.M)) for x in logs]
assert all(raw_flags) or not any(raw_flags), 'mixed transports'
meta=[re.search(r'META run=(\d+) nodes=(\d+) id=(\d+) seconds=(\d+) size=(\d+) local=(\d+) capacity=(\d+)', x) for x in logs]
assert all(meta), 'missing run metadata'
settings=[tuple(map(int,m.groups())) for m in meta]
assert all((a[0],a[1],a[3],a[4],a[5])==(settings[0][0],n,seconds,settings[0][4],settings[0][5]) and a[2]==i for i,a in enumerate(settings,1)), 'mismatched run metadata'
orders=[re.search(r'^META .* order=(overlap|parallel|sequential)$',x,re.M) for x in logs]
assert all(orders) and all(m[1]=='sequential' for m in orders), 'STRICT requires sequential on all nodes'
works=[re.search(r'^WORK_ROUNDS (\d+)$',x,re.M) for x in logs]
assert all(works) and len({m[1] for m in works})==1, 'mixed work rounds'
if all(raw_flags) and any(orders):
    profiles=[re.search(r'^RAW_PHYSICAL .* order=(overlap|parallel|sequential) bypass=([01]) rx_ring=([01])$',x,re.M) for x in logs]
    assert all(profiles) and len({m.groups() for m in profiles})==1 and profiles[0][1]==orders[0][1], 'mixed/missing physical mode'
new_profiles=[re.search(r'^MAXRAW_PROFILE (\S+) \| LPI_REQUEST ([01])$',x,re.M) for x in logs]
if any(new_profiles):assert all(new_profiles) and len({m.groups() for m in new_profiles})==1,'mixed MAXRAW profile requests'
counts=[{'attempts':0,'all_valid':0,'strict_pass':0,'goal_120_pass':0,'all_local_120_pass':0,'sent_blocks':0,'master_late_or_invalid':0,'all_valid_completed_in_window':0,'strict_completed_in_window':0} for _ in range((seconds+59)//60)]
paths=[p/f'node{i}.bin' for i in range(1,n+1)]; sizes=[x.stat().st_size for x in paths]
assert sizes[0]>0 and len(set(sizes))==1, f'unequal/empty evidence: {sizes}'
assert 'DURATION_OK' in logs[0] and all('STOP RECEIVED' in x for x in logs[1:]), 'incomplete duration/stop'
for i,(log,size) in enumerate(zip(logs,sizes),1):
    m=re.search(r'ATTEMPTS (\d+) \| SENT (\d+) \| VALID (\d+) \| FAILED (\d+)',log)
    assert m and int(m[1])==size, 'incorrect attempt count'
    with (p/f'node{i}.bin.hist.csv').open() as f:
        hist=list(csv.DictReader(f))
    assert len(hist)==1001 and all(sum(int(row[k]) for row in hist)==int(m[3]) for k in ('send','exchange','processing','cycle')), 'histogram count mismatch'

completion=p/'node1.bin.completion.bin'
assert completion.stat().st_size==sizes[0], 'completion evidence length mismatch'
tail=0; strict_tail=0; local_goal=[0]*n; local_valid=[0]*n; local_sent=[0]*n; master_finished=[0]*len(counts)
with ExitStack() as stack:
    files=[stack.enter_context(x.open('rb')) for x in paths+[completion]]
    while True:
        data=[f.read(262144) for f in files]
        if not data[0]:break
        for entry in zip(*data):
            row=entry[:-1]; finish=entry[-1]
            m=row[0]>>4; assert m<len(counts) and (finish==15 or m<=finish<len(counts)), "invalid minute evidence"
            b=counts[m]; b['attempts']+=1
            good=all(x&1 for x in row); bad=bool(row[0]&4)
            for i,x in enumerate(row):
                local_goal[i]+=bool(x&8);local_valid[i]+=bool(x&1);local_sent[i]+=bool(x&2)
                assert not x&8 or x&1, 'goal flag on invalid cycle'
            b['goal_120_pass']+=good and not bool(row[0]&8) and not bad
            b['all_local_120_pass']+=good and not any(x&8 for x in row) and not bad
            b['all_valid']+=good;b['strict_pass']+=good and not bad;b['master_late_or_invalid']+=bad;b['sent_blocks']+=sum(bool(x&2) for x in row)
            if finish!=15:
                master_finished[finish]+=bool(row[0]&1)
                counts[finish]['all_valid_completed_in_window']+=good
                counts[finish]['strict_completed_in_window']+=good and not bad
            else:
                tail+=good; strict_tail+=good and not bad
for i,log in enumerate(logs):
    m=re.search(r'GOAL_120_LATE_VALID (\d+) \| DEADLINE_200_LATE_VALID (\d+)',log)
    a=re.search(r'ATTEMPTS (\d+) \| SENT (\d+) \| VALID (\d+) \| FAILED (\d+)',log)
    assert m and int(m[1])==local_goal[i] and int(a[2])==local_sent[i] and int(a[3])==local_valid[i], 'local evidence/log mismatch'
with (p/'node1.bin.minutes.csv').open() as f:
    rows=list(csv.DictReader(f))
assert len(rows)==len(counts)
for i,(b,r) in enumerate(zip(counts,rows)):
    assert b['attempts']==int(r['attempts']) and b['master_late_or_invalid']==int(r['failed_by_start']) and master_finished[i]==int(r['valid_completed_in_window'])
with (p/'global_minutes.csv').open('w',newline='') as f:
    w=csv.DictWriter(f,fieldnames=['minute',*counts[0]]);w.writeheader();w.writerows(dict(minute=i+1,**b) for i,b in enumerate(counts))
t={k:sum(b[k] for b in counts) for k in counts[0]}; t['all_valid_finished_after_window']=tail;t['strict_finished_after_window']=strict_tail;assert t['all_valid_completed_in_window']+tail==t['all_valid'];assert t['strict_completed_in_window']+strict_tail==t['strict_pass'];t['data_datagrams']=sum(int(re.search(r'DATA_DATAGRAMS (\d+)',x)[1]) for x in logs);t['control_datagrams']=sum(int(m[1]) for x in logs if (m:=re.search(r'CONTROL_DATAGRAMS (\d+)',x)));t['order']=orders[0][1] if all(orders) else 'legacy sequential';t['run']=settings[0][0];t['payload_bytes']=settings[0][4];t['environment']='physical mode' if all(raw_flags) else ('UNIX simulation' if all('UNIX_SIMULATION' in x for x in logs) else 'nonphysical/unidentified');t['transport']='AF_PACKET' if all(raw_flags) else ('AF_UNIX simulation' if all('UNIX_SIMULATION' in x for x in logs) else 'unidentified');t['duration_seconds']=seconds;t['nodes']=n;t['goal_120_pass_all']=t['goal_120_pass']==t['attempts'];t['work_rounds']=int(works[0][1]);t['functional_pass']=t['all_valid']==t['attempts'];t['strict_pass_all']=t['strict_pass']==t['attempts'];t['globally_incomplete_or_invalid']=t['attempts']-t['all_valid'];t['globally_valid_late_200']=t['all_valid']-t['strict_pass'];t['pass_200_percent']=100*t['strict_pass']/t['attempts'];t['late_200_percent_all_attempts']=100*t['globally_valid_late_200']/t['attempts'];t['invalid_percent_all_attempts']=100*t['globally_incomplete_or_invalid']/t['attempts'];(p/'summary.json').write_text(json.dumps(t,indent=2)+'\n');print(json.dumps(t,indent=2));print('Duration completed; see separate functional and strict timing results.')
