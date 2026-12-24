#!/usr/bin/env python3
"""Screen a tour for missed frame budgets, including flagged frames and transitions.

Usage: python3 Tools/3ds/stereo_budget.py path/to/tour/NNN > intervals.csv
The CSV is diagnostic. Execution includes waits and is not per-core utilization.
Heap samples cover only two allocators. Visual review, a full RAM census and
hardware provenance are independent requirements, even for an on-time interval.
"""
import argparse
import csv
from itertools import groupby
from pathlib import Path
import sys

from analyze_cadence import CLOCK, read_step

FIELDS = ('case', 'stage', 'room', 'phase', 'scene', 'flags', 'first', 'last', 'frames', 'fps',
          'worst_ms', 'missed_30', 'exec_over_80pct', 'exec_max_ms', 'gpu_max_ms', 'draws_max',
          'linear_free_min', 'game_free_min', 'rendering', 'timing')


def rendering(scene):
    if not scene & 128:
        return 'unknown'
    kinds = ['stereo' if scene & 64 else 'mono']
    if scene & 32:
        kinds.append('incomplete')
    if scene & 16:
        kinds.append('reduced')
    return '+'.join(kinds)


def intervals(number, frames):
    def key(r):
        return (r.stage.rstrip(b'\0').decode('ascii'), r.room, r.phase, r.scene, r.flags)

    previous = None
    for (stage, room, phase, scene, flags), group in groupby(frames, key):
        rows = list(group)
        for r in rows:
            if r.ticks <= 0 or (previous is not None and r.frame != previous + 1):
                raise ValueError(f'case {number}, frame {r.frame}: bad cadence or discontinuity')
            previous = r.frame
        elapsed = sum(r.ticks for r in rows)
        # One clock tick of rounding at the frame boundary. Keep every stall.
        late = sum(r.ticks > (CLOCK + 29) // 30 for r in rows)
        over = sum(r.cpu * 30 > 800000 for r in rows)
        heaps = [(r.linear_free, r.game_free) for r in rows if r.linear_free or r.game_free]
        yield dict(case=number, stage=stage, room=room, phase=phase, scene=scene & 15,
                   flags=flags, first=rows[0].frame, last=rows[-1].frame, frames=len(rows),
                   fps=round(len(rows) * CLOCK / elapsed, 4),
                   worst_ms=round(max(r.ticks for r in rows) * 1000 / CLOCK, 4),
                   missed_30=late, exec_over_80pct=over, exec_max_ms=max(r.cpu for r in rows) / 1000,
                   gpu_max_ms=max(r.gpu for r in rows) / 1000, draws_max=max(r.draws for r in rows),
                   linear_free_min=min((v[0] for v in heaps), default=''),
                   game_free_min=min((v[1] for v in heaps), default=''),
                   rendering=rendering(scene), timing='over' if late or over else 'within')


def report(tour, output):
    info = dict(line.split('=', 1) for line in (tour / 'tour.txt').read_text().splitlines() if '=' in line)
    expected = int(info['zones'])
    if not 0 < expected <= 65535:
        raise ValueError('invalid case count')
    writer = csv.DictWriter(output, fieldnames=FIELDS)
    writer.writeheader()
    problems = 0
    previous = None
    for number in range(1, expected + 1):
        try:
            frames = read_step(tour / f'cadence-{number:03}.bin', number)
            rows = list(intervals(number, frames))
            if not rows:
                raise ValueError('empty trace')
        except (OSError, ValueError) as exc:
            writer.writerow(dict(case=number, timing='missing' if isinstance(exc, FileNotFoundError) else 'invalid'))
            if not isinstance(exc, FileNotFoundError):
                print(exc, file=sys.stderr)
            previous = None
            problems += 1
            continue
        if previous is not None and rows[0]['first'] != previous + 1:
            print(f'frame discontinuity before case {number}', file=sys.stderr)
            problems += 1
        previous = rows[-1]['last']
        writer.writerows(rows)
        problems += any(r['timing'] != 'within' or r['rendering'] != 'stereo' for r in rows)
    complete = (info.get('mode') == 'everything' and info.get('result') == 'complete'
                and int(info.get('zones_finished', 0)) == expected and info.get('failures') == '0')
    print(f'{problems} case or continuity issues, full tour reported complete: {complete}. '
          'Verify provenance, room outcomes, CPU, RAM and both eyes separately.', file=sys.stderr)
    return complete and problems == 0


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('tour', type=Path)
    sys.exit(0 if report(parser.parse_args().tour, sys.stdout) else 1)
