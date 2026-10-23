"""Compare countdown and disc-request cadence in full/half-budget experiments."""
import argparse
import csv
import hashlib
import json
from pathlib import Path

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('directory',type=Path)
a=p.parse_args()
root=a.directory
read=lambda p:list(csv.DictReader(p.open()))
report={}
for name in ['baseline/clock-probe','half-budget']:
    path=root/name/'clocks.csv'
    rows=read(path)
    # Log PCs are after the operand access; 3299 follows DEC 48,Y.
    rows=[r for r in rows if int(r['address'])==0xaf00 and int(r['pc'])==0x3299]
    fields=[int(r['field']) for r in rows]
    gaps=[y-x for x,y in zip(fields,fields[1:])]
    assert len(fields)==6 and gaps==[20]*5
    report[name]={'transition_fields':fields,'digit_values':[int(r['value']) for r in rows],
                  'field_intervals':gaps,'seconds_per_interval':20*1001/60000,
                  'csv_sha256':hashlib.sha256(path.read_bytes()).hexdigest()}
before=read(root/'baseline/clock-probe/fields.csv')
half=read(root/'half-budget/fields.csv')[800:]
assert len(before)==len(half)
assert [(r['frame'],r['step']) for r in before[900:]]==[(r['frame'],r['step']) for r in half[900:]]
report['same_disc_requests_after_startup_alignment']=True
report['comparison_to_previous_29_97_host_mapping_seconds']=20*1001/30000
report['hardware_reference']={
    'url':'https://www.youtube.com/watch?v=ecVcA3l6v3E&t=14s',
    'title':'Williams Star Rider Arcade Game Original Hardware',
    'uploader':'kcd',
    'player_rate':1,
    'method':'Read-only paused browser video inspection, 8 frame-step keys per sample; each key advanced about 1/24 second.',
    'samples':[
        {'seconds':14.252505,'visible':'5 red; 4/3/2/1/0 blue'},
        {'seconds':14.585838,'visible':'5/4 red; 3/2/1/0 blue'},
        {'seconds':14.919171,'visible':'5/4 red; 3 yellow; 2/1/0 blue'},
        {'seconds':15.252504,'visible':'5/4 red; 3/2 yellow; 1/0 blue'},
        {'seconds':15.585837,'visible':'5/4 red; 3/2 yellow; 1 green; 0 blue'},
        {'seconds':15.919170,'visible':'BLAST OFF'},
    ],
    'limits':'Sampled states rather than exact transition onsets; uploaded recording, not an instrumented physical machine. Does not validate all CPU/peripheral timings.'
}
(root/'summary.json').write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps(report,indent=2))
