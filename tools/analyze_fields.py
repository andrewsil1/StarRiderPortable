"""Verify field replay accounting and compare decoder-free and live requests."""
import argparse
import csv
import hashlib
import json
import statistics
from pathlib import Path

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('directory', type=Path)
a = p.parse_args()
root = a.directory
live = list(csv.DictReader((root/'live/playback.csv').open()))
motion = list(csv.DictReader((root/'field-motion.csv').open()))
assert len(live) == len(motion) == 2400
assert [(r['tick'],r['frame'],r['step']) for r in live] == [(r['tick'],r['frame'],r['step']) for r in motion]
for i, r in enumerate(live):
    assert int(r['rendered_samples']) == (i+1)*48000*1001//60000
    assert int(r['sound_cycles']) == ((i+1)*2000000*1001+59999)//60000
    assert int(r['main_instructions']) == (i+1)*256*135
values = lambda key: [float(r[key]) for r in live]
def stats(values):
    s = sorted(values)
    return dict(median=statistics.median(s), p95=s[int((len(s)-1)*.95)], maximum=max(s))
sample = live[1600:1699]
changes = sum(x['frame'] != y['frame'] for x,y in zip(sample,sample[1:]))
assert changes == 49
holds = []
start = 0
for i in range(1,len(live)+1):
    if i==len(live) or live[i]['frame'] != live[start]['frame']:
        if i-start >= 20:
            holds.append(dict(start_field=start, fields=i-start, frame=int(live[start]['frame'])))
        start=i
result = dict(
    fields=len(live), expected_duration_seconds=len(live)*1001/60000,
    identical_live_and_headless_requests=True,
    sound_cycles=int(live[-1]['sound_cycles']), samples=int(live[-1]['rendered_samples']),
    effective_main_cycle_mhz=int(live[-1]['main_cycles'])/(len(live)*1001/60000)/1e6,
    moving_window=dict(first_field=1600,last_field=1698,changes=changes,intervals=98,
                       updates_hz=changes/98*60000/1001),
    paint_interval_ms=stats(values('paint_interval_ms')[1:]),
    work_ms=stats(values('work_ms')),
    fields_ready_after_deadline=sum(v>0 for v in values('ready_lateness_ms')),
    resets=int(live[-1]['resets']), busy_slot_resets=int(live[-1]['busy_slot_resets']),
    held_source_runs=holds,
    software_measurement_only=True,
)
files=[root/'live/playback.csv',root/'field-motion.csv',root/'legacy-motion.csv']
result['sha256']={str(f):hashlib.sha256(f.read_bytes()).hexdigest() for f in files}
(root/'summary.json').write_text(json.dumps(result,indent=2)+'\n')
print(json.dumps(result,indent=2))
