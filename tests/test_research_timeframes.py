import unittest

import numpy as np
import pandas as pd

from research.lab.backtest import evaluate_stateful
from research.lab.timeframes import resample_complete_bars, add_timeframe_context


class TimeframeShiftTests(unittest.TestCase):
    def test_resampling_drops_incomplete_trailing_bars(self):
        start = (1_700_000_000_000 // (24 * 3_600_000)) * (24 * 3_600_000)
        rows = []
        for i in range(26):
            price = 100.0 + i
            rows.append({
                "timestamp_ms": start + i * 3_600_000,
                "open": price,
                "high": price + 1,
                "low": price - 1,
                "close": price + 0.5,
                "volume_quote_usdt": 1000.0,
                "instrument_id": "BTC-USDT-SWAP",
            })
        hourly = {"BTC-USDT-SWAP": pd.DataFrame(rows)}
        four_hour = resample_complete_bars(hourly, 1, 4)["BTC-USDT-SWAP"]
        daily = resample_complete_bars(hourly, 1, 24)["BTC-USDT-SWAP"]
        self.assertEqual(len(four_hour), 6)
        self.assertEqual(len(daily), 1)
        self.assertTrue((four_hour.timestamp_ms.diff().dropna() == 4 * 3_600_000).all())

    def test_4h_and_1d_contexts_do_not_use_future_hourly_candles(self):
        start = (1_700_000_000_000 // (24 * 3_600_000)) * (24 * 3_600_000)
        n = 17_520
        ts = start + np.arange(n, dtype=np.int64) * 3_600_000
        x = np.arange(n, dtype=float)
        close = 100.0 + 0.015 * x + 2.0 * np.sin(x / 47.0)
        hourly = pd.DataFrame({
            "timestamp_ms": ts,
            "open": close - 0.1,
            "high": close + 0.8,
            "low": close - 0.8,
            "close": close,
            "volume_quote_usdt": 10000.0 + (x % 17) * 100.0,
            "instrument_id": "BTC-USDT-SWAP",
        })
        cutoff_index = 10_000
        cutoff_ms = int(ts[cutoff_index])
        mutated = hourly.copy()
        mutated.loc[mutated.index >= cutoff_index, ["open", "high", "low", "close"]] *= 0.65

        base4 = resample_complete_bars({"BTC-USDT-SWAP": hourly}, 1, 4)
        changed4 = resample_complete_bars({"BTC-USDT-SWAP": mutated}, 1, 4)
        f4 = add_timeframe_context(base4, 4, 24)["BTC-USDT-SWAP"]
        f4m = add_timeframe_context(changed4, 4, 24)["BTC-USDT-SWAP"]
        target4 = cutoff_ms - 4 * 3_600_000
        row4 = f4.loc[f4.timestamp_ms == target4].iloc[0]
        row4m = f4m.loc[f4m.timestamp_ms == target4].iloc[0]
        self.assertEqual(int(row4["ichimoku_mtf_state"]), int(row4m["ichimoku_mtf_state"]))

        base1d = resample_complete_bars({"BTC-USDT-SWAP": hourly}, 1, 24)
        changed1d = resample_complete_bars({"BTC-USDT-SWAP": mutated}, 1, 24)
        d1 = add_timeframe_context(base1d, 24, 168)["BTC-USDT-SWAP"]
        d1m = add_timeframe_context(changed1d, 24, 168)["BTC-USDT-SWAP"]
        target_day = (cutoff_ms // (24 * 3_600_000)) * (24 * 3_600_000) - 24 * 3_600_000
        row1 = d1.loc[d1.timestamp_ms == target_day].iloc[0]
        row1m = d1m.loc[d1m.timestamp_ms == target_day].iloc[0]
        self.assertEqual(int(row1["ichimoku_mtf_state"]), int(row1m["ichimoku_mtf_state"]))

    def test_stateful_backtest_infers_4h_and_daily_intervals(self):
        for interval_hours in (4, 24):
            interval_ms = interval_hours * 3_600_000
            n = 800 if interval_hours == 24 else 4800
            ts = 1_700_000_000_000 + np.arange(n, dtype=np.int64) * interval_ms
            close = 100.0 + np.arange(n, dtype=float) * 0.03
            frame = pd.DataFrame({
                "timestamp_ms": ts,
                "open": close - 0.02,
                "high": close + 0.2,
                "low": close - 0.2,
                "close": close,
                "atr14": np.full(n, 1.0),
                "ichimoku_mtf_state": np.ones(n, dtype=int),
            })
            report = evaluate_stateful({"BTC-USDT-SWAP": frame}, "ichimoku_mtf_state")
            self.assertEqual(report["bar_interval_ms"], interval_ms)
            self.assertTrue(report["complete_bar_grid"])
            self.assertFalse(report["complete_hourly_grid"])
            self.assertEqual(report["sharpe_status"], "COMPUTED_COMPLETE_BAR_GRID")
            self.assertTrue(report["trades"])
            for trade in report["trades"]:
                expected_hours = (
                    trade["exit_timestamp_ms"] - trade["entry_timestamp_ms"]
                ) / 3_600_000
                self.assertAlmostEqual(trade["holding_hours"], expected_hours)
            self.assertGreaterEqual(report["mean_holding_hours"], interval_hours)


if __name__ == "__main__":
    unittest.main()
