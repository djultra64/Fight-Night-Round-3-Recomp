"""Native launcher glyph parity against the source generator. Work: djultra64."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class NativeGlyphParity(unittest.TestCase):
    def test_prepare_only_matches_all_python_glyph_overrides(self):
        package_path = os.environ.get("FNR3_NATIVE_PACKAGE")
        if not package_path:
            self.skipTest("Set FNR3_NATIVE_PACKAGE to a built native launcher package")
        package = Path(package_path).resolve()
        launcher = package / ("fnr3-launcher.exe" if os.name == "nt" else "fnr3-launcher")
        game = Path(os.environ.get("FNR3_TEST_GAME_DATA", ROOT / "assets")).resolve()
        self.assertTrue((game / "default.xex").is_file(), "Provide the original game files")

        with tempfile.TemporaryDirectory() as directory:
            work = Path(directory)
            actual = work / "user" / "input-glyphs"
            expected = work / "reference"
            result = subprocess.run(
                [str(launcher), "--prepare-only", "--game-data-root", str(game),
                 "--user-data-root", str(work / "user"), "--cache-root", str(work / "cache")],
                cwd=package, capture_output=True, text=True, timeout=300,
            )
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertTrue((actual / "manifest.json").is_file(), "Glyph preparation produced no manifest")
            subprocess.run(
                [sys.executable, str(ROOT / "tools/port-input/build_glyph_overrides.py"),
                 "--output", str(expected), "--game-data-root", str(game)],
                check=True, capture_output=True, timeout=120,
            )

            def manifest(directory):
                contents = json.loads((directory / "manifest.json").read_text(encoding="utf-8"))
                for entry in contents["files"]:
                    entry["path"] = Path(entry["path"]).as_posix()
                return contents

            reference = manifest(expected)
            self.assertEqual(len(reference["files"]), 96)
            self.assertEqual(manifest(actual), reference)
            self.assertEqual(
                {file.relative_to(actual) for file in actual.rglob("*.big")},
                {file.relative_to(expected) for file in expected.rglob("*.big")},
            )
            for entry in reference["files"]:
                relative = Path(entry["family"]) / entry["path"]
                with self.subTest(file=relative):
                    self.assertEqual((actual / relative).read_bytes(), (expected / relative).read_bytes())


if __name__ == "__main__":
    unittest.main()
