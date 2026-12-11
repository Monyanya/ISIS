#!/usr/bin/env python3
"""Verify the submitted 60-second run on three physical PCs."""

import csv
from pathlib import Path
import re


ROOT = Path(__file__).resolve().parents[1]
DATA = ROOT / 'results' / 'physical-60s'
SUMMARY_MARKER = '# chain_poc summary'
SAMPLE = re.compile(r'sample cycle=(\d+) duration_ns=(\d+) partials_seen=(\d+) valid=([01])$')
THRESHOLD_NS = 200_000


def require(condition, message):
    if not condition:
        raise SystemExit(message)


def read_csv(name):
    with (DATA / name).open(encoding='utf-8', newline='') as stream:
        return list(csv.DictReader(stream))


def check_histogram(name, durations):
    lower = 0
    recorded = 0
    for bucket in read_csv(name):
        start = int(bucket['bin_start_ns'])
        end = int(bucket['bin_end_ns'])
        count = int(bucket['count'])
        require(start == lower and end > start, f'{name}: invalid bin limits')
        require(count == sum(start <= ns < end for ns in durations), f'{name}: wrong bin count')
        lower = end
        recorded += count
    require(recorded == len(durations), f'{name}: total differs from the CSV')
    return recorded


def main():
    summary = (DATA / 'chain_summary.txt').read_text(encoding='utf-8').strip()
    log = (DATA / 'node1.log').read_text(encoding='utf-8')
    messages, marker, logged_summary = log.partition(SUMMARY_MARKER)
    require(marker and summary == (marker + logged_summary).strip(), 'Summary differs from the log')
    require('all 2 responders READY' in messages, 'Missing READY from two responders')
    require((DATA / 'node1.rc').read_text().strip() == '0', 'The coordinator exited with an error')

    fields = dict(line.split('=', 1) for line in summary.splitlines()[1:])
    duration, nodes, started, completed, timeouts, invalid = (
        int(fields[key]) for key in ('duration_s', 'node_count', 'cycles_started',
                                    'cycles_completed', 'timeouts', 'invalid_results')
    )
    require(duration == 60 and nodes == 3 and fields['responders'] == '2', 'Unexpected run settings')
    require(started == completed + timeouts, 'Cycle counters disagree')
    rows = read_csv('chain_samples.csv')
    ids = [int(row['cycle_id']) for row in rows]
    require(ids and ids[0] == 1 and ids[-1] <= started and ids == sorted(set(ids)), 'Unexpected cycle IDs')
    logged_samples = [
        tuple(map(int, match.groups()))
        for line in messages.splitlines() if (match := SAMPLE.search(line))
    ]
    durations = []
    samples = []
    for row in rows:
        ns = int(row['duration_ns'])
        require(int(fields['min_ns']) <= ns <= int(fields['max_ns']), 'Duration outside the summary range')
        require(round(float(row['duration_us']) * 1000) == ns, 'Invalid duration units')
        require(int(row['over_200us']) == (ns > THRESHOLD_NS), 'Incorrect threshold flag')
        samples.append((int(row['cycle_id']), ns, int(row['partials_seen']), int(row['result_valid'])))
        durations.append(ns)
    require(samples == logged_samples, 'CSV differs from logged samples')
    max_ns = int(fields['max_ns'])
    over = int(fields['over_200us_count'])
    require(0 <= over <= completed and (over > 0) == (max_ns > THRESHOLD_NS),
            'Summary maximum and threshold counter disagree')
    require(sum(ns > THRESHOLD_NS for ns in durations) <= over, 'CSV exceeds summary counter')
    require(sum(valid == 0 for _, _, _, valid in samples) <= invalid, 'Invalid result counters disagree')
    histogram = check_histogram('timing_hist_all.csv', durations)
    check_histogram('timing_hist_node01.csv', durations)

    print(f'duration_s={duration} nodes={nodes} cycles_started={started} cycles_completed={completed}')
    print(f'timeouts={timeouts} invalid_results={invalid} over_200us={fields["over_200us_count"]}')
    print(' '.join(f'{key}_us={float(fields[key + "_ns"]) / 1000:.3f}'
                   for key in ('min', 'avg', 'max', 'p50', 'p95', 'p99')))
    print(f'samples={len(rows)} histogram_count={histogram} exit_code=0')
    print(f'unfinished_cycles={started - completed} cycle_accounting=PASS')
    print('completed_at_least_100000=' + ('PASS' if completed >= 100_000 else 'FAIL'))
    print('completed_within_200us=' + ('PASS' if over == 0 else 'FAIL'))
    print('valid_completed_results=' + ('PASS' if invalid == 0 else 'FAIL'))


if __name__ == '__main__':
    main()
