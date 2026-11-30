import unittest

from research.lab.pbo import compute_pbo_cscv


class PboCscvTests(unittest.TestCase):
    def _series(self):
        timestamps = [1_700_000_000_000 + i * 14_400_000 for i in range(120)]
        result = {}
        for name, bias in [("b", 0.0010), ("c", 0.0007), ("d", 0.0004)]:
            result[name] = [
                {"timestamp_ms": ts, "return": bias + (0.0002 if i % 2 else -0.0002)}
                for i, ts in enumerate(timestamps)
            ]
        # Candidate A is very strong in the first six blocks and weak in the last six.
        result["a"] = [
            {
                "timestamp_ms": ts,
                "return": (
                    0.012 + (0.001 if i % 2 else -0.001)
                    if i < 60
                    else -0.004 + (0.001 if i % 2 else -0.001)
                ),
            }
            for i, ts in enumerate(timestamps)
        ]
        return result

    def test_cscv_computes_all_half_sample_splits(self):
        result = compute_pbo_cscv(self._series(), block_count=12)
        self.assertEqual(result["status"], "COMPUTED")
        self.assertEqual(result["split_count"], 924)
        self.assertEqual(result["candidate_count"], 4)
        self.assertGreaterEqual(result["pbo"], 0.0)
        self.assertLessEqual(result["pbo"], 1.0)
        self.assertEqual(result["gate_status"], "PASS" if result["pbo"] < 0.5 else "FAIL")

    def test_cscv_rejects_candidate_timestamp_grid_mismatch(self):
        series = self._series()
        series["d"] = series["d"][1:]
        result = compute_pbo_cscv(series, block_count=12)
        self.assertEqual(result["status"], "UNAVAILABLE")
        self.assertEqual(result["reason"], "candidate_timestamp_grid_mismatch")

    def test_cscv_requires_a_candidate_universe(self):
        result = compute_pbo_cscv({"only": []}, block_count=12)
        self.assertEqual(result["status"], "UNAVAILABLE")
        self.assertEqual(result["reason"], "fewer_than_four_candidates")

    def test_cscv_rejects_nonfinite_returns(self):
        series = self._series()
        series["a"][0]["return"] = float("nan")
        result = compute_pbo_cscv(series, block_count=12)
        self.assertEqual(result["status"], "UNAVAILABLE")
        self.assertEqual(result["reason"], "nonfinite_return:a")


if __name__ == "__main__":
    unittest.main()
