#!/usr/bin/env python3
"""Offline HTML/SVG reports and photo-friendly terminal summaries (Python 3 only)."""
import argparse
import csv
import html
import json
import pathlib
import sys
from types import SimpleNamespace
from verify_run import LIMIT, load, stats, verify

METRICS = [('send_ns','Отправка (вызовы отправки, не доставка)'),
           ('exchange_ns','Обмен (локальный интервал)'),
           ('processing_ns','Обработка (проверка содержимого)'),
           ('cycle_ns','Обмен + обработка (локальный цикл)')]


def values(rows, key):
    return [r[key] for r in rows.values() if r['sent'] and r['complete'] and r['valid'] and r[key] >= 0]


def fmt(ns):
    return f'{ns/1000:.3f}' if ns is not None else '—'


def metric_cells(a):
    s = stats(a)
    return [str(s['n']), *(fmt(s[k]) for k in ('min_ns','avg_ns','max_ns','p99_ns'))] if s else ['0','—','—','—','—']


def local_summary(path, args, node):
    rows = load(path, node, args)
    good = sum(r['sent'] and r['complete'] and r['valid'] for r in rows.values())
    missing = args.iterations - len(rows)
    observed = sum(args.nodes-1-r['received_mask'].bit_count() for r in rows.values()) if hasattr(int,'bit_count') else sum(args.nodes-1-bin(r['received_mask']).count('1') for r in rows.values())
    print(f'=== RUN {args.run} | PC {node}/{args.nodes} | {args.size} B | N={args.iterations} ===')
    print(f'Rows: {len(rows)} | Local valid: {good} | Invalid/absent: {args.iterations-good}')
    print(f'Missing blocks observed: {observed} | Unknown blocks: {missing*(args.nodes-1)}')
    print('Completed valid local samples (all times in us):')
    print(f'{"Metric":<12}{"N":>9}{"MIN":>11}{"AVG":>11}{"MAX":>13}{"P99":>11}')
    for key,_ in METRICS:
        n,lo,avg,hi,p99 = metric_cells(values(rows,key))
        print(f'{key[:-3]:<12}{n:>9}{lo:>11}{avg:>11}{hi:>13}{p99:>11}')
    if node == 1:
        late = sum(r['complete'] and r['cycle_ns']>LIMIT for r in rows.values())
        unknown = args.iterations-sum(r['complete'] and r['cycle_ns']>=0 for r in rows.values())
        fails = missing+sum(r['miss'] for r in rows.values())
        print(f'PC1 deadline 200 us: late completed={late}; unknown/incomplete={unknown}; failed={fails}')
        print('PC1 local: '+('PASS' if not fails else 'FAIL')+' | Global validity: NOT VERIFIED')
        a=[r['cycle_ns'] for r in rows.values() if r['cycle_ns']>=0]
        if a: print('MAX recorded attempt (incl. timeout): '+fmt(max(a))+' us')
    else:
        print('Global deadline is measured on PC1; this is a local report only.')
    print(f'CSV: {path.name}')
    return 0


def histogram(a, title, fixed=False):
    # Fixed 0..200 us plus explicit overflow, or full-range histogram (all samples).
    if not a: return '<p>Нет измерений.</p>'
    top = 36; left = 64; w = 740; h = 228; base = top+h
    upper = LIMIT if fixed else max(max(a),1)
    bins = 20
    counts=[0]*(bins+int(fixed))
    for v in a:
        i = bins if fixed and v>upper else min(bins-1, v*bins//upper)
        counts[i]+=1
    peak=max(counts) or 1; bw=w/len(counts)
    svg=[f'<svg viewBox="0 0 840 325" role="img" aria-label="{html.escape(title)}">',
         f'<text x="{left}" y="22" class="chart-title">{html.escape(title)}</text>']
    for j in range(5):
        y=base-j*h/4
        svg += [f'<line x1="{left}" y1="{y}" x2="{left+w}" y2="{y}" class="grid"/>', f'<text x="{left-8}" y="{y+4}" text-anchor="end">{round(peak*j/4)}</text>']
    for i,c in enumerate(counts):
        x=left+bw*i; bh=h*c/peak
        label='>200' if fixed and i==bins else f'{upper*i/bins/1000:.3f}–{upper*(i+1)/bins/1000:.3f}'
        svg.append(f'<rect x="{x+1:.2f}" y="{base-bh:.2f}" width="{bw-2:.2f}" height="{bh:.2f}" fill="{"#b64238" if fixed and i==bins else "#3276a8"}"><title>{label} мкс: {c}</title></rect>')
    for i in range(0,bins+1,5):
        x=left+i*bw
        svg.append(f'<text x="{x:.2f}" y="{base+18}" text-anchor="middle">{upper*i/bins/1000:.3g}</text>')
    if fixed:
        x=left+bins*bw
        svg += [f'<line x1="{x}" y1="{top}" x2="{x}" y2="{base}" stroke="#b64238" stroke-width="2" stroke-dasharray="5 3"/>',f'<text x="{x+bw/2}" y="{base+18}" text-anchor="middle">&gt;200</text>']
    svg += [f'<text x="{left+w/2}" y="{base+39}" text-anchor="middle">Время, мкс</text>', '</svg>',f'<p class="note">N = {len(a):,}; максимум {fmt(max(a))} мкс. '+(f'Последний столбец: {counts[-1]} измерений строго больше 200 мкс.' if fixed else 'Полная шкала, без исключения выбросов.')+'</p>']
    return ''.join(svg)


def infographic(series,title):
    maximum=max((v for a in series.values() for v in a),default=1) or 1
    svg=[f'<svg viewBox="0 0 840 {48+108*len(series)}" role="img" aria-label="{html.escape(title)}"><text x="12" y="22" class="chart-title">{html.escape(title)}</text>']
    for i,(name,a) in enumerate(series.items()):
        s=stats(a); y=45+i*108
        svg.append(f'<text x="12" y="{y}" class="chart-title">{html.escape(name)} (N={len(a)})</text>')
        if not s: continue
        for j,(k,color) in enumerate(zip(('min','avg','max'),('#4b8b73','#3276a8','#bd7432'))):
            v=s[k+'_ns']; yy=y+9+j*26; bar=530*v/maximum
            svg.extend([f'<text x="12" y="{yy+14}">{k.upper()}</text>', f'<rect x="70" y="{yy}" width="530" height="17" rx="2" fill="#edf1f4"/>', f'<rect x="70" y="{yy}" width="{bar:.3f}" height="17" rx="2" fill="{color}"/>',f'<text x="615" y="{yy+14}">{fmt(v)} мкс</text>'])
    svg.append('</svg>')
    return ''.join(svg)


STYLE='''body{margin:32px auto;max-width:980px;padding:0 20px;font:15px/1.5 system-ui,sans-serif;color:#20303f;background:white} h1{font-size:28px} h2{margin-top:32px;border-top:1px solid #dce2e7;padding-top:16px;font-size:21px} h3{font-size:17px} table{width:100%;border-collapse:collapse;font-variant-numeric:tabular-nums} td,th{padding:7px 10px;text-align:right;border-bottom:1px solid #dce2e7} td:first-child,th:first-child{text-align:left} th{background:#edf1f4} svg{width:100%;max-width:840px;display:block;margin:10px auto;font:11px system-ui,sans-serif} .chart-title{font-size:13px;font-weight:600}.grid{stroke:#dce2e7;stroke-width:1}.note{font-size:13px;color:#53616e}.fail{color:#a02f26;font-weight:bold}.pass{color:#21694d;font-weight:bold} .meta{background:#f2f5f7;padding:12px 16px} @media print{body{margin:0}svg{break-inside:avoid}h2,h3{break-after:avoid}}'''


def table(headers, rows):
    return '<table><thead><tr>'+''.join(f'<th>{html.escape(str(s))}</th>' for s in headers)+'</tr></thead><tbody>'+''.join('<tr>'+''.join(f'<td>{html.escape(str(v))}</td>' for v in row)+'</tr>' for row in rows)+'</tbody></table>'


def report(folder,args,environment):
    # Revalidate raw data every time. Never use a preexisting summary as proof.
    rc=verify(args)
    result=json.loads((folder/'verification.json').read_text())
    data={i:load(folder/f'node{i}.csv',i,args) if (folder/f'node{i}.csv').is_file() else {} for i in range(1,args.nodes+1)}
    sent={f'ПК {i}':values(rows,'send_ns') for i,rows in data.items()}
    master=data[1]
    all_master=[r['cycle_ns'] for r in master.values() if r['complete'] and r['cycle_ns']>=0]
    attempts=[r['cycle_ns'] for r in master.values() if r['cycle_ns']>=0]
    global_times=[master[k]['cycle_ns'] for k in master if all(k in rows and rows[k]['sent'] and rows[k]['complete'] and rows[k]['valid'] for rows in data.values())]
    out=['<!doctype html><html lang="ru"><meta charset="utf-8"><title>ControlSystem — отчёт</title><style>'+STYLE+'</style><body>', '<h1>ControlSystem · отчёт об испытании</h1>',f'<p class="meta">Испытание {args.run} · {args.nodes} ПК · {args.size} байт полезных данных на узел · {args.iterations:,} циклов<br>Среда (указана оператором): {html.escape(environment)}. Норматив ПК1: 200 мкс, ориентир 120 мкс.</p>',f'<p class="{"pass" if rc==0 else "fail"}">Строгий критерий: {"ВЫПОЛНЕН" if rc==0 else "НЕ ВЫПОЛНЕН"}. Успешно {args.iterations-result["strict_fail"]:,} / {args.iterations:,} циклов.</p>', '<p>Критерий: все ПК получили и проверили данные, ПК1 завершил локальный обмен и обработку не позднее 200 мкс. Не подтверждает общий момент окончания удалённой обработки. Часы разных ПК не вычитаются.</p>']
    out.append(table(['Показатель','Количество'],[(title,result[key]) for key,title in [('all_valid','Функционально корректные циклы'),('incomplete','Функционально неполные/некорректные'),('master_late','Завершённые циклы ПК1 >200 мкс'),('master_unknown','Нет завершённого измерения ПК1'),('strict_fail','Не прошли строгий критерий (без двойного счёта)'),('missing_block_observations','Неполученные блоки по имеющимся журналам'),('unknown_block_observations','Блоки, о которых нет сведений'),('missing_rows','Отсутствующие строки')]]))
    out.append('<h2>1. Отдельная инфографика времени передачи</h2><p>Длительность локальных вызовов отправки блоков, не односторонняя задержка доставки. Только завершённые и корректные локальные циклы. Сетевой обмен отдельно показан ниже.</p>')
    out.append(infographic(sent,'MIN / AVG / MAX — отправка по контроллерам'))
    out.append(infographic({'ПК 1 — полный обмен':values(master,'exchange_ns')},'MIN / AVG / MAX — интервал обмена, без обработки'))
    rows=[(f'ПК {i}: {label}',*metric_cells(values(rs,key))) for i,rs in data.items() for key,label in METRICS]
    out.append('<h2>2. Статистика (мкс)</h2><p>Все локальные корректные измерения, включая превышения. Неизвестные длительности не заменены нулями. P99 — 99-й процентиль.</p>')
    out.append(table(['Показатель','N','MIN','AVG','MAX','P99'],rows+ [('ПК1: все завершённые циклы',*metric_cells(all_master)),('ПК1: циклы с валидностью всех ПК',*metric_cells(global_times)),('ПК1: все измеренные попытки, включая таймауты',*metric_cells(attempts))]))
    out.append('<h2>3. Гистограмма системы</h2><p>Время полного локального цикла ПК1. Все завершённые измерения, даже если проверка данных не прошла; незавершённые попытки отдельно.</p>')
    out.append(histogram(all_master,'Система — 0–200 мкс и превышения',True));out.append(histogram(all_master,'Система — полная шкала'));out.append(histogram(attempts,'Все измеренные попытки ПК1, включая таймауты'))
    out.append('<h2>4. Гистограммы каждого контроллера</h2><p>Локальный старт ПК1 — начало отправки; у остальных — получение первого пакета цикла. Это разные локальные интервалы.</p>')
    for i,rs in data.items():
        out.append(f'<h3>ПК {i}</h3><p>Локальных корректных циклов: {len(values(rs,"cycle_ns")):,} / {args.iterations:,}.</p>')
        out.append(histogram(values(rs,'exchange_ns'),f'ПК {i} — обмен'))
        out.append(histogram(values(rs,'cycle_ns'),f'ПК {i} — полный локальный цикл'))
    out.append('<p class="note">Источник: node1.csv … nodeN.csv. Объединённые записи: merged.csv. Проверка: verification.json. Отчёт строится после испытания и не влияет на измеряемый код.</p></body></html>')
    dest=folder/'report.html';dest.write_text('\n'.join(out),encoding='utf-8');print('HTML:',dest)
    return rc


def main():
    p=argparse.ArgumentParser(description=__doc__);sub=p.add_subparsers(dest='mode',required=True)
    for mode in ('local','full'):
        s=sub.add_parser(mode);s.add_argument('path',type=pathlib.Path);s.add_argument('--nodes',type=int,choices=[3,4],required=True);s.add_argument('--iterations',type=int,required=True);s.add_argument('--size',type=int,default=1000);s.add_argument('--run',type=int,required=True)
        if mode=='local':s.add_argument('--id',type=int,required=True)
        else:s.add_argument('--environment',choices=['loopback','physical','unknown'],default='unknown')
    a=p.parse_args()
    if not 1<=a.iterations<=1_000_000 or not 1000<=a.size<=50000 or not 1<=a.run<=4294967295 or (a.mode=='local' and not 1<=a.id<=a.nodes):p.error('invalid test parameters')
    try:
        if a.mode=='local':return local_summary(a.path,a,a.id)
        a.folder=str(a.path);return report(a.path,a,a.environment)
    except (OSError,ValueError) as e: print(f'INVALID: {e}',file=sys.stderr);return 1

if __name__=='__main__':sys.exit(main())
