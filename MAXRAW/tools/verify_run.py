#!/usr/bin/env python3
"""Strict offline validation of a single run, never invents missing timings."""
import argparse
import csv
import json
import pathlib
import sys

FIELDS = ('run seq id nodes payload_bytes received_mask sent complete valid send_ns exchange_ns processing_ns cycle_ns last_ns miss').split()
LIMIT = 200_000


def load(path, node, args):
    with path.open(newline='') as f:
        reader = csv.DictReader(f)
        if reader.fieldnames != FIELDS:
            raise ValueError(f'{path}: wrong CSV header')
        rows = {}
        for line, raw in enumerate(reader, 2):
            if None in raw or any(v is None for v in raw.values()):
                raise ValueError(f'{path}:{line}: malformed row')
            r = {k: int(v) for k, v in raw.items()}
            if (r['run'], r['id'], r['nodes'], r['payload_bytes']) != (args.run, node, args.nodes, args.size):
                raise ValueError(f'{path}:{line}: run/id/nodes/payload mismatch')
            seq = r['seq']
            mask = ((1 << args.nodes) - 1) ^ (1 << (node - 1))
            if not 1 <= seq <= args.iterations or seq in rows:
                raise ValueError(f'{path}:{line}: duplicate or invalid sequence')
            if r['received_mask'] < 0 or r['received_mask'] & ~mask:
                raise ValueError(f'{path}:{line}: impossible receive mask')
            if any(r[k] not in (0, 1) for k in ('sent','complete','valid')):
                raise ValueError(f'{path}:{line}: invalid flags')
            if any(r[k] < -1 for k in ('send_ns','exchange_ns','processing_ns','cycle_ns','last_ns')):
                raise ValueError(f'{path}:{line}: invalid time')
            if r['valid'] and not r['complete']:
                raise ValueError(f'{path}:{line}: valid incomplete row')
            if r['sent'] and r['send_ns'] < 0:
                raise ValueError(f'{path}:{line}: missing send duration')
            if r['complete']:
                if r['received_mask'] != mask or not r['sent'] or min(r['exchange_ns'],r['processing_ns'],r['cycle_ns']) < 0 or r['cycle_ns'] != r['exchange_ns'] + r['processing_ns'] or r['send_ns'] > r['exchange_ns']:
                    raise ValueError(f'{path}:{line}: inconsistent completed cycle')
                if node == 1 and not 0 <= r['last_ns'] <= r['exchange_ns']:
                    raise ValueError(f'{path}:{line}: last packet time inconsistent')
            if node == 1:
                expected = int(not (r['complete'] and r['valid'] and r['sent']) or r['cycle_ns'] > LIMIT)
            else:
                expected = -1
            if r['miss'] != expected:
                raise ValueError(f'{path}:{line}: incorrect deadline flag')
            rows[seq] = r
    return rows


def stats(values):
    if not values:
        return None
    a = sorted(values)
    return {'n': len(a), 'min_ns': a[0], 'avg_ns': sum(a)/len(a), 'max_ns': a[-1], 'p99_ns': a[(99*len(a)+99)//100-1]}


def verify(args):
    folder = pathlib.Path(args.folder)
    data = {}
    missing_files = []
    for i in range(1, args.nodes + 1):
        path = folder / f'node{i}.csv'
        if path.is_file():
            data[i] = load(path, i, args)
        else:
            missing_files.append(i)
            data[i] = {}
    counts = dict(all_valid=0, incomplete=0, master_late=0, master_unknown=0, strict_fail=0, missing_rows=0, missing_block_observations=0, unknown_block_observations=0)
    master_times = []
    master_attempts = []
    peer_stats = {}
    for i, rs in data.items():
        good = [r for r in rs.values() if r['complete'] and r['valid'] and r['sent']]
        peer_stats[str(i)] = {'rows': len(rs), 'valid_cycles': len(good), 'send': stats([r['send_ns'] for r in good]), 'exchange': stats([r['exchange_ns'] for r in good]), 'processing': stats([r['processing_ns'] for r in good]), 'cycle': stats([r['cycle_ns'] for r in good])}
    with (folder/'merged.csv').open('w', newline='') as f:
        writer = csv.writer(f)
        writer.writerow(['seq','all_valid','master_cycle_ns','master_exchange_ns','master_last_ns','master_processing_ns','master_late','strict_pass','missing_rows','missing_blocks_observed','unknown_blocks'])
        for seq in range(1,args.iterations+1):
            rs = [data[i].get(seq) for i in range(1,args.nodes+1)]
            master = rs[0]
            valid = all(r is not None and r['complete'] and r['valid'] and r['sent'] for r in rs)
            missing = sum(r is None for r in rs)
            missing_blocks = sum(args.nodes-1-bin(r['received_mask']).count('1') for r in rs if r is not None)
            unknown = missing*(args.nodes-1)
            known_time = master is not None and master['complete'] and master['cycle_ns'] >= 0
            late = known_time and master['cycle_ns'] > LIMIT
            passed = valid and known_time and not late
            counts['all_valid'] += valid
            counts['incomplete'] += not valid
            counts['master_late'] += late
            counts['master_unknown'] += not known_time
            counts['strict_fail'] += not passed
            counts['missing_rows'] += missing
            counts['missing_block_observations'] += missing_blocks
            counts['unknown_block_observations'] += unknown
            if master is not None and master['cycle_ns'] >= 0:
                master_attempts.append(master['cycle_ns'])
            if known_time:
                master_times.append(master['cycle_ns'])
            writer.writerow([seq,int(valid),*(master[k] if master is not None else -1 for k in ('cycle_ns','exchange_ns','last_ns','processing_ns')), int(late) if known_time else -1,int(passed),missing,missing_blocks,unknown])
    result = {'run':args.run,'nodes':args.nodes,'iterations':args.iterations,'payload_bytes':args.size,'deadline_ns':LIMIT,'missing_files':missing_files,**counts,'master_completed_cycle':stats(master_times),'master_recorded_attempts':stats(master_attempts),'per_node_valid_local':peer_stats,'strict_pass':counts['strict_fail']==0,'scope':'Master local exchange + processing deadline and all-node functional validity; does not prove common remote processing deadline.'}
    (folder/'verification.json').write_text(json.dumps(result,indent=2)+'\n')
    print(f"{args.nodes} nodes, {args.iterations} cycles: all valid {counts['all_valid']}, master late {counts['master_late']}, master unknown {counts['master_unknown']}, strict failures {counts['strict_fail']}")
    if master_times:
        x=result['master_completed_cycle']; print('Master completed cycles (us): min/avg/max',*(f'{x[k]/1000:.3f}' for k in ('min_ns','avg_ns','max_ns')))
    return 0 if result['strict_pass'] else 2


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('folder');p.add_argument('--nodes',type=int,choices=[3,4],required=True);p.add_argument('--iterations',type=int,required=True);p.add_argument('--size',type=int,default=1000);p.add_argument('--run',type=int,required=True)
    a=p.parse_args()
    if not 1 <= a.iterations <= 1_000_000 or not 1000 <= a.size <= 50000 or not 1 <= a.run <= 4294967295: p.error('invalid test parameters')
    try: return verify(a)
    except (OSError,ValueError) as e: print(f'INVALID: {e}',file=sys.stderr);return 1

if __name__=='__main__': sys.exit(main())
