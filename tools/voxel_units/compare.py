#!/usr/bin/env python3
"""Measure voxel silhouettes against the captured OXCE art, without a running game.

Set OXC3D_VOXELDUMP to an empty directory before loading a battle. Run
  python3 tools/voxel_units/compare.py DIR > scores.csv
on separate dumps of the same units to compare builds. Use --unit 1 on
coarse builds. A separate hit hash covers all sizes, including tanks.
Phase -1 measures the body alone. Additional rows include the gear and
identify the captured stance and aim. Walking uses 0..7, collapse uses fallN.
Left leg scores report both raw and source-aligned phases when available.
"""
import argparse
import csv
import hashlib
from math import cos, floor, pi, sin
from pathlib import Path
import sys

SIZE = 64
AREA = SIZE * SIZE


def mask(data, index):
    pixels = data[index * AREA:(index + 1) * AREA]
    if len(pixels) != AREA:
        raise ValueError(f"truncated sprite at index {index}")
    return {(i % SIZE, i // SIZE) for i, pixel in enumerate(pixels) if pixel}


def project(points, direction, unit, floor_y=40):
    c, s = cos(direction * pi / 4) * unit, sin(direction * pi / 4) * unit
    pixels = set()
    for right, ahead, up in points:
        x, y = right * c + ahead * s, right * s - ahead * c
        u, v = floor(32 + x - y), floor(floor_y + (x + y) / 2 - up * unit)
        if 0 <= u < SIZE and 0 <= v < SIZE:
            pixels.add((u, v))
    return pixels


def missing(a, b):
    # A voxel centre and the sprite edge can legitimately be a pixel apart.
    return sum(all((x + i, y + j) not in b for i in (-1, 0, 1) for j in (-1, 0, 1))
               for x, y in a - b)


def mirrored_offset(right, left):
    """Use art alone. A mirrored sheet repeats the near leg on both sides.

    The world-space gait alternates feet. Only offset the reference when
    the same-phase mirror is distinctly closer than the opposite step.
    """
    if not all(right) or not all(left):
        return 0
    mirrored = [{(SIZE - 1 - x, y) for x, y in frame} for frame in right]

    def mismatch(offset):
        return sum(len(frame ^ left[(t + offset) % 8]) for t, frame in enumerate(mirrored))

    return 4 if mismatch(0) < 0.9 * mismatch(4) else 0


def scores(job, unit):
    meta = job.read_text().splitlines()[0].split()
    hits = job.with_suffix('.hits')
    if hits.is_file():
        yield job.stem, 'hits', '', '', '', '', '', '', hashlib.sha256(hits.read_bytes()).hexdigest()
    big = meta[meta.index('big') + 1] == '1'
    whole = meta[meta.index('whole') + 1] == '1'
    points, parts = [], []
    for line in job.with_suffix('.points').read_text().splitlines():
        fields = line.split()
        points.append(tuple(map(float, fields[:3])))
        parts.append(int(fields[3]))
    if not points:
        raise ValueError(f"empty model in {job}")
    frames = job.with_suffix('.frames').read_bytes()

    def measure(phase, direction, art, pose):
        if not art:
            return
        body = project(pose, direction, unit, 48 if big else 40)
        lost, extra = missing(art, body), missing(body, art)
        error = 50 * (lost / len(art) + extra / len(body)) if body else 100
        yield job.stem, phase, direction, len(art), len(body), lost, extra, round(error, 4), ''

    def body_points(pose, selected):
        return (p for p, part in zip(pose, parts) if part in selected)

    stance = 'kneel' if job.stem.endswith('k') else 'stand'
    if meta[meta.index('aiming') + 1] == '1':
        stance += '-aim'
    if 5 in parts:
        stance += '-equipped'
    for direction in range(8):
        art = set().union(*(mask(frames, part * 8 + direction) for part in range(4)))
        yield from measure(-1, direction, art, body_points(points, (1, 2, 3, 4)))
        if not big and stance != 'stand':
            art.update(mask(frames, 32 + direction), mask(frames, 40 + direction))
            yield from measure(stance, direction, art, points)
    if big:
        return
    deaths = job.with_suffix('.deaths').read_bytes()
    for i in range(int(meta[meta.index('deaths') + 1])):
        fall = job.with_suffix(f'.fall{i}.points')
        if not fall.is_file():
            raise ValueError(f"missing collapse pose {fall}")
        pose = [tuple(map(float, line.split()[:3])) for line in fall.read_text().splitlines()]
        yield from measure(f'fall{i}', 3, mask(deaths, i), pose)
    walk = job.with_suffix('.walkframes')
    # Walking uses the standing model. Kneel-low deliberately lowers
    # the torso and can completely cover the legs in a folded pose.
    if job.stem.endswith('k') or meta[meta.index('aiming') + 1] == '1' or not walk.exists():
        return
    frames = walk.read_bytes()
    opposite = job.with_suffix('.walkleft')
    left = []
    if opposite.is_file() and not whole:
        data = opposite.read_bytes()
        for view in range(2):
            right = [mask(frames, (2 * t + view) * 3) for t in range(8)]
            other = [mask(data, 2 * t + view) for t in range(8)]
            left.append((other, mirrored_offset(right, other)))
    with job.with_suffix('.walk').open() as poses:
        for t in range(8):
            pose = []
            for _ in points:
                phase, x, y, z = poses.readline().split()
                if int(phase) != t:
                    raise ValueError(f"misaligned walk at {job}, phase {t}")
                pose.append((float(x), float(y), float(z)))
            for view, direction in enumerate((1, 2)):
                # Multipart walk references contain only the legs and arms.
                base = (2 * t + view) * 3
                art = set().union(*(mask(frames, base + i) for i in range(3)))
                yield from measure(t, direction, art, body_points(pose, (1, 2, 3, 4) if whole else (2, 3, 4)))
                if left:
                    other, offset = left[view]
                    yield from measure(f'raw{t}', 6 - direction, other[t], body_points(pose, (4,)))
                    yield from measure(f'aligned{t}+{offset}', 6 - direction, other[(t + offset) % 8],
                                       body_points(pose, (4,)))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    parser.add_argument('--unit', type=float, default=0.5, choices=(0.5, 1))
    args = parser.parse_args()
    output = csv.writer(sys.stdout)
    output.writerow(('model', 'phase', 'view', 'sprite_px', 'voxel_px', 'missing', 'extra', 'error_pct', 'hits_sha256'))
    count = 0
    for job in sorted(args.directory.glob('unit*.job')):
        for result in scores(job, args.unit):
            output.writerow(result)
            count += 1
    if not count:
        sys.exit('No comparable model dumps found')
