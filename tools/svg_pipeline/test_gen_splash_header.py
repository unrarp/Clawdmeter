"""
Behavior-pinning test for gen_splash_header.py's generate().

Regression guard: generate() must honor manifest.json's "palette_size" over
the module's PALETTE_SIZE default when emitting SPLASH_PALETTE_SIZE.

Run with stdlib python:
    python3 test_gen_splash_header.py -v
"""

import json
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_splash_header as g


class PaletteSizeRegressionTests(unittest.TestCase):
    def test_generate_uses_manifest_palette_size_not_default(self):
        manifest_palette_size = 8
        self.assertNotEqual(
            manifest_palette_size,
            g.PALETTE_SIZE,
            "test manifest must differ from the hardcoded default to be a real regression check",
        )

        with tempfile.TemporaryDirectory() as in_dir, tempfile.TemporaryDirectory() as out_dir:
            manifest = {
                "palette_size": manifest_palette_size,
                "animations": [
                    {
                        "name": "test anim",
                        "group": "idle",
                        "width": 1,
                        "height": 1,
                        "frame_count": 1,
                        "holds": [60],
                        "palette": ["#000000"],
                        "bin": "test_anim.bin",
                    }
                ],
            }
            with open(os.path.join(in_dir, "manifest.json"), "w", encoding="utf-8") as f:
                json.dump(manifest, f)
            # 1 frame * 1 width * 1 height = 1 byte of index data.
            with open(os.path.join(in_dir, "test_anim.bin"), "wb") as f:
                f.write(b"\x00")

            out_file = os.path.join(out_dir, "splash_animations.h")
            g.generate(in_dir, out_file)

            with open(out_file, encoding="utf-8") as f:
                header = f.read()

        match = None
        for line in header.splitlines():
            if line.startswith("#define SPLASH_PALETTE_SIZE"):
                match = line
                break
        self.assertIsNotNone(match, "SPLASH_PALETTE_SIZE define not found in generated header")
        emitted_size = int(match.split()[-1])
        self.assertEqual(emitted_size, manifest_palette_size)
        self.assertNotEqual(emitted_size, g.PALETTE_SIZE)


if __name__ == "__main__":
    unittest.main()
