"""Compare live presentation cadence, audio queues and captured scene geometry."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import statistics
import math

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('baseline', type=Path)
p.add_argument('candidate', type=Path)
p.add_argument('output', type=Path)
a = p.parse_args()
period = 1001 * 1000 / 30000
def percentile(values, q):
    values = sorted(values)
    at = (len(values)-1)*q
    lo = int(at)
    return values[lo]+(values[min(lo+1,len(values)-1)]-values[lo])*(at-lo)
def summary(path):
    rows = list(csv.DictReader((path/'playback.csv').open()))
    values = lambda field: [float(row[field]) for row in rows]
    intervals = values('paint_interval_ms')[1:]
    work = values('work_ms')
    queue = [float(r['queued_samples'])/48 for r in rows if int(r['position_valid'])]
    result = {
        'refreshes': len(rows), 'final_frame': int(rows[-1]['frame']),
        'mean_fps': 1000/statistics.mean(intervals),
        'paint_interval_ms': {'p50': statistics.median(intervals), 'p95': percentile(intervals,.95),
                              'p99': percentile(intervals,.99), 'max': max(intervals)},
        'interval_error_rms_ms': math.sqrt(statistics.mean((v-period)**2 for v in intervals)),
        'intervals_above_50_ms': sum(v>50 for v in intervals),
        'work_ms': {'p50': statistics.median(work), 'p95': percentile(work,.95), 'max': max(work)},
        'core_ms_median': statistics.median(values('core_ms')),
        'video_ms_median': statistics.median(values('video_ms')),
        'work_over_budget': sum(v>period for v in work),
        'queue_ms': {'p50': statistics.median(queue), 'p95': percentile(queue,.95), 'max': max(queue)},
        'resets': int(rows[-1]['resets']), 'busy_slot_resets': int(rows[-1]['busy_slot_resets']),
    }
    if 'rendered_samples' in rows[-1]:
        assert all(int(r['rendered_samples']) == (i+1)*48000*1001//30000 for i,r in enumerate(rows))
        row=rows[-1]
        result['rendered_samples']=int(row['rendered_samples'])
        result['main_effective_mhz']=int(row['main_cycles'])/(int(row['rendered_samples'])/48000)/1e6
        result['sound_effective_mhz']=int(row['sound_cycles'])/(int(row['rendered_samples'])/48000)/1e6
    if 'ready_lateness_ms' in rows[-1]:
        result['frames_ready_after_deadline']=sum(float(r['ready_lateness_ms'])>0 for r in rows)
    return result,rows
report={}
report['baseline'],before=summary(a.baseline)
report['candidate'],after=summary(a.candidate)
fields=['tick','frame','step','displacement','expanded','left','right']
report['same_gameplay_requests']=[tuple(r[k] for k in fields) for r in before]==[tuple(r[k] for k in fields) for r in after]
report['scene_hashes_match']={}
for path in a.baseline.glob('*.ppm'):
    other=a.candidate/path.name
    report['scene_hashes_match'][path.name]=other.exists() and hashlib.sha256(path.read_bytes()).digest()==hashlib.sha256(other.read_bytes()).digest()
assert report['same_gameplay_requests'] and all(report['scene_hashes_match'].values())
a.output.write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps(report,indent=2))
