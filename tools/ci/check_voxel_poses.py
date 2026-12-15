#!/usr/bin/env python3
"""Exercise the voxel comparison tool with tiny, asset-free sprite dumps."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'voxel_units'))
from compare import AREA, SIZE, mirrored_offset, scores


class VoxelPoses(unittest.TestCase):
    def test_mirrored_walk(self):
        right = [{(20 + t, 30)} for t in range(8)]
        left = [{(SIZE - 1 - 20 - t, 30)} for t in range(8)]
        self.assertEqual(mirrored_offset(right, left), 4)
        self.assertEqual(mirrored_offset(right, left[4:] + left[:4]), 0)
        self.assertEqual(mirrored_offset(right[:1] * 8, left[:1] * 8), 0)
        self.assertEqual(mirrored_offset(right, left[:7] + [set()]), 0)

    def test_pose_rows(self):
        with tempfile.TemporaryDirectory() as folder:
            for big in (False, True):
                job = Path(folder) / ('tank.job' if big else 'unit1_4k.job')
                job.write_text(f'big {int(big)} whole 0 aiming {int(not big)} deaths 0\n')
                job.with_suffix('.points').write_text('0 0 0 1\n0 0 8 5\n')
                frames = bytearray(48 * AREA)
                for d in range(8):
                    foot = (48 if big else 40) * SIZE + 32
                    frames[d * AREA + foot] = 1
                    frames[(32 + d) * AREA + foot - 4 * SIZE] = 1
                job.with_suffix('.frames').write_bytes(frames)
                job.with_suffix('.deaths').touch()
                # A kneeling model must never consume the walking reference.
                job.with_suffix('.walkframes').touch()
                rows = list(scores(job, 0.5))
                self.assertEqual(len(rows), 8 if big else 16)
                for _, phase, _, art, model, _, _, error, _ in rows:
                    self.assertIn(phase, (-1, 'kneel-aim-equipped'))
                    self.assertEqual(art, 1 if phase == -1 else 2)
                    self.assertEqual((model, error), (art, 0))


if __name__ == '__main__':
    unittest.main()
