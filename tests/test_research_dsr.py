import unittest
import numpy as np

from research.lab.dsr import compute_dsr


REGISTRATION = {
    "registration_id": "dsr-cscv-v1.0",
    "method": {
        "name": "BAILEY_LOPEZ_DE_PRADO_DEFLATED_SHARPE_RATIO_2014",
        "candidate_count": 6,
        "euler_mascheroni_constant": 0.5772156649015329,
        "significance_threshold": 0.95,
        "trial_scope": "FAMILY_LOCAL_TEST",
    },
}
CANDIDATES = ["A", "B", "C", "D", "E", "F"]


class DsrTests(unittest.TestCase):
    def _series(self, seed=7, mean=0.001):
        rng = np.random.default_rng(seed)
        values = rng.normal(mean, 0.01, 500)
        return [{"timestamp_ms": i * 14_400_000, "return": float(v)} for i, v in enumerate(values)]

    def _family(self, mean=0.001):
        return {name: self._series(seed=7 + index, mean=mean + index * 0.0001) for index, name in enumerate(CANDIDATES)}

    def test_dsr_computes_on_aligned_family(self):
        result = compute_dsr(self._family(), "A", CANDIDATES, REGISTRATION, periods_per_year=2190.0)
        self.assertEqual(result["status"], "COMPUTED")
        self.assertEqual(result["candidate_count"], 6)
        self.assertEqual(result["sample_size"], 500)
        self.assertGreaterEqual(result["dsr_probability"], 0.0)
        self.assertLessEqual(result["dsr_probability"], 1.0)

    def test_candidate_universe_mismatch_is_unavailable(self):
        family = self._family()
        family.pop("F")
        result = compute_dsr(family, "A", CANDIDATES, REGISTRATION, periods_per_year=2190.0)
        self.assertEqual(result["status"], "UNAVAILABLE_CANDIDATE_UNIVERSE_MISMATCH")

    def test_mismatched_timestamps_are_unavailable(self):
        family = self._family()
        family["F"][-1]["timestamp_ms"] += 1
        result = compute_dsr(family, "A", CANDIDATES, REGISTRATION, periods_per_year=2190.0)
        self.assertEqual(result["status"], "UNAVAILABLE_MISMATCHED_OOS_GRID")

    def test_duplicate_timestamp_is_unavailable(self):
        family = self._family()
        family["A"][-1]["timestamp_ms"] = family["A"][-2]["timestamp_ms"]
        result = compute_dsr(family, "A", CANDIDATES, REGISTRATION, periods_per_year=2190.0)
        self.assertEqual(result["status"], "UNAVAILABLE_INVALID_RETURN_SERIES")

    def test_expected_max_threshold_increases_with_trial_count(self):
        family = self._family()
        six = compute_dsr(family, "A", CANDIDATES, REGISTRATION, periods_per_year=2190.0)
        names12 = [f"C{index}" for index in range(12)]
        family12 = {f"C{index}": family[CANDIDATES[index % 6]] for index in range(12)}
        reg12 = {**REGISTRATION, "method": {**REGISTRATION["method"], "candidate_count": 12}}
        twelve = compute_dsr(family12, "C0", names12, reg12, periods_per_year=2190.0)
        self.assertGreater(twelve["expected_max_sharpe_per_period"], six["expected_max_sharpe_per_period"])

    def test_non_excess_kurtosis_is_reported(self):
        family = self._family()
        result = compute_dsr(family, "A", CANDIDATES, REGISTRATION, periods_per_year=2190.0)
        self.assertGreater(result["kurtosis_non_excess"], 0.0)
        self.assertNotIn("excess_kurtosis", result)


if __name__ == "__main__":
    unittest.main()
