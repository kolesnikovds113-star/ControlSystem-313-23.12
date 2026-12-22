#!/usr/bin/env python3
"""Create standalone HTML from verified timed evidence (no dependencies)."""
import csv, html, json, re, sys
from pathlib import Path
p=Path(sys.argv[1]); s=json.loads((p/'summary.json').read_text()); esc=html.escape
if s['order']!='sequential':raise SystemExit('Not a STRICT run')
metrics={'send':'Отправка (системные вызовы)','exchange':'Обмен','processing':'Обработка','cycle':'Обмен + обработка'}
logs=[(p/f'node{i}.log').read_text() for i in range(1,4)]
hists=[list(csv.DictReader((p/f'node{i}.bin.hist.csv').open())) for i in range(1,4)]
parts=['<!DOCTYPE html><html lang="ru"><meta charset="utf-8"><title>STRICT — отчёт</title><style>body{font:16px Arial,sans-serif;max-width:1000px;margin:32px auto;padding:0 20px;color:#172838}table{border-collapse:collapse;width:100%;margin:16px 0}th,td{border-bottom:1px solid #d5dce3;padding:10px;text-align:right}th:first-child,td:first-child{text-align:left}h2{margin-top:36px}svg{width:100%;height:auto}small{color:#566575}</style><body>']
parts.append(f'<h1>STRICT — опыт {s["run"]}</h1><p>{esc(s["environment"])} · {s["duration_seconds"]} с · {s["payload_bytes"]} Б · 1 → 2 → 3 → 1</p>')
if s['transport']!='AF_PACKET':parts.append('<p><strong>Симуляция, не измерение физической сети.</strong></p>')
parts.append('<table><tr><th>Показатель</th><th>Количество</th></tr>')
for k,name in [('attempts','Попытки'),('all_valid','Корректные на всех ПК'),('goal_120_pass','В пределах 120 мкс по ПК1'),('strict_pass','В пределах 200 мкс по ПК1'),('all_valid_finished_after_window','Корректные, завершённые на ПК1 после окна')]:parts.append(f'<tr><td>{name}</td><td>{s[k]:,}</td></tr>')
parts.append('</table><p>Функциональный результат: '+('PASS' if s['functional_pass'] else 'FAIL')+'; норматив 200 мкс: '+('PASS' if s['strict_pass_all'] else 'FAIL')+'.</p>')
if 'pass_200_percent' in s:parts.append(f'<p>В пределах 200 мкс: {s["pass_200_percent"]:.4f}% всех попыток; корректных, но поздних: {s["late_200_percent_all_attempts"]:.4f}%; неполных/некорректных: {s["invalid_percent_all_attempts"]:.4f}%.</p>')
parts.append('<h2>MIN / AVG / MAX (мкс)</h2><table><tr><th>ПК / метрика</th><th>MIN</th><th>AVG</th><th>MAX</th></tr>')
values={}
for i,log in enumerate(logs,1):
 for k,name in metrics.items():
  m=re.search(r'^'+k+r'\s+([\d.eE+-]+)\s+([\d.eE+-]+)\s+([\d.eE+-]+)$',log,re.M)
  if m:values[(i,k)]=tuple(float(x) for x in m.groups())
  parts.append(f'<tr><td>ПК {i} — {name}</td>'+(''.join(f'<td>{x:.3f}</td>' for x in values[(i,k)]) if m else '<td colspan="3">Нет корректных измерений</td>')+'</tr>')
parts.append('</table>')
m=re.search(r'^LAST_FROM_3_US (.+)$',logs[0],re.M)
if m:parts.append('<p>ПК1, получение последнего блока ПК3 (MIN AVG MAX, мкс): '+esc(m[1])+'</p>')
for i,log in enumerate(logs,1):
 for key in ('FIRST_2_US','DELTA_2_TO_3_US','WAIT_PRIOR_US'):
  m=re.search(r'^'+key+r' (.+)$',log,re.M)
  if m:parts.append(f'<p>ПК{i}, {key} (MIN AVG MAX, мкс): {esc(m[1])}</p>')
def bars(vals,title):
    vmax=max(vals+[1]);w=700;step=w/len(vals)
    out=[f'<svg viewBox="0 0 760 250" role="img"><text x="42" y="18" font-size="13">{esc(title)}</text><line x1="42" y1="205" x2="742" y2="205" stroke="#667"/>']
    for i,v in enumerate(vals):
        h=v/vmax*170
        out.append(f'<rect x="{42+i*step:.2f}" y="{205-h:.2f}" width="{max(.1,step-1):.2f}" height="{h:.2f}" fill="{"#a84b3b" if i==len(vals)-1 else "#3276a8"}"><title>{v}</title></rect>')
    out+=['<text x="42" y="224" font-size="11">0</text><text x="710" y="224" font-size="11">≥1000</text><text x="320" y="242" font-size="12">Время, мкс (шаг 10)</text></svg>']
    return ''.join(out)
parts.append('<h2>Гистограммы</h2><p><small>Шаг 10 мкс; последний столбец — все ≥1000 мкс. Высота — число корректных локальных измерений. Неполные попытки учитываются отдельно, а не как нулевое время.</small></p>')
for i,h in enumerate(hists,1):
 for k,name in metrics.items():
  v=[sum(int(r[k]) for r in h[j:j+10]) for j in range(0,1000,10)]+[int(h[1000][k])]
  parts.append(bars(v,f'ПК {i}: {name}'))
parts.append('<h2>Отдельная инфографика отправки</h2>')
maxv=max([x for (i,k),v in values.items() if k=='send' for x in v]+[1])
for i in range(1,4):
 if (i,'send') not in values:continue
 parts.append(f'<h3>ПК {i}</h3><svg viewBox="0 0 760 100">')
 for j,(label,v) in enumerate(zip(('MIN','AVG','MAX'),values[i,'send'])):
  y=j*29+6;parts.append(f'<text x="5" y="{y+15}" font-size="12">{label}</text><rect x="60" y="{y}" height="18" width="{v/maxv*550:.2f}" fill="{["#4b8b73","#3276a8","#bd7432"][j]}"/><text x="620" y="{y+15}" font-size="12">{v:.3f} мкс</text>')
 parts.append('</svg>')
parts.append('<p><small>Локальные таймеры ведомых не синхронизированы с ПК1. Общая валидность проверена по трём журналам. Время отправки не означает время доставки.</small></p></body></html>')
(p/'report.html').write_text(''.join(parts),encoding='utf-8');print(p/'report.html')
