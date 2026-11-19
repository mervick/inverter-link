import contextlib
from io import StringIO
import json
from pathlib import Path
import tempfile
import unittest

from tools.rf_analyzer import analyze, capture_summary, signature


class AnalyzerTests(unittest.TestCase):
    def test_signature_quantizes_polarity_and_duration(self):
        self.assertEqual(signature([340, -710, 345]), ((1, 3), (-1, 7), (1, 3)))

    def test_summary(self):
        self.assertIn("3 pulses", capture_summary(
            {"frequency_mhz": 433.92, "modulation": "ook", "pulses_us": [300, -600, 300]}
        ))

    def test_analyze_groups_close_repetitions(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "sample.jsonl"
            captures = [
                {"type": "capture", "frequency_mhz": 433.92, "modulation": "ook",
                 "pulses_us": [300, -600, 300, -600] * 5},
                {"type": "capture", "frequency_mhz": 433.92, "modulation": "ook",
                 "pulses_us": [310, -610, 305, -590] * 5},
            ]
            path.write_text("\n".join(json.dumps(e) for e in captures))
            output = StringIO()
            with contextlib.redirect_stdout(output):
                analyze(path)
            self.assertIn("Group 1: captures 1, 2", output.getvalue())


if __name__ == "__main__":
    unittest.main()
