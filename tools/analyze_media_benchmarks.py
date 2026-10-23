"""Summarize replay timing while distinguishing processing from device pacing."""
from pathlib import Path
import argparse
import csv
import json
import math
import statistics


def distribution(values):
    values = sorted(values)
    return {'mean': statistics.mean(values), 'p50': values[math.ceil(len(values)*.50)-1],
            'p95': values[math.ceil(len(values)*.95)-1],
            'p99': values[math.ceil(len(values)*.99)-1], 'max': values[-1]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    args = parser.parse_args()
    result = []
    for path in sorted(args.directory.glob('[0-9]*-*.json')):
        if not path.stem.split('-')[0].isdigit():
            continue
        summary = json.loads(path.read_text())
        rows = list(csv.DictReader(Path(str(path)+'.fields.csv').open()))
        if len(rows) != summary['fields']:
            raise ValueError(f'Incomplete field records: {path}')
        keys = ['core_ms', 'video_ms', 'compose_ms', 'presentation_call_ms', 'audio_ms']
        work = [sum(float(row[key]) for key in keys) for row in rows]
        nonwait = ([cost-float(row['output_wait_ms']) for cost, row in zip(work, rows)]
                   if 'output_wait_ms' in rows[0] else None)
        budget = 1001/60
        item = {'run': path.stem, 'summary': summary, 'total_producer_work_ms': distribution(work),
                'mean_work_without_output_wait_ms': statistics.mean(work)-summary['workload_busy_slot_wait_ms']/len(rows),
                'processing_ms': distribution(nonwait) if nonwait is not None else None,
                'p95_processing_headroom_percent': 100*(1-distribution(nonwait)['p95']/budget) if nonwait is not None else None,
                'processing_over_budget_fields': sum(value>budget for value in nonwait) if nonwait is not None else None,
                'stage_ms': {key: distribution([float(row[key]) for row in rows]) for key in keys}}
        result.append(item)
    baseline = result[0]['summary']
    invariants = ['fields', 'request_hash', 'ram_hash', 'vram_hash', 'nvram_hash', 'cycles',
                  'sound_cycles', 'rendered_samples', 'submitted_samples', 'played_samples']
    if not all(item['summary'][key] == baseline[key] for item in result for key in invariants):
        raise ValueError('Replay/core accounting differs between runs')
    (args.directory/'analysis.json').write_text(json.dumps(result, indent=2))
    for item in result:
        print(item['run'], 'processing', item['processing_ms'],
              'p95 headroom', item['p95_processing_headroom_percent'])


if __name__ == '__main__':
    main()
