from __future__ import annotations

import io
import sys
import unittest
import zipfile
from pathlib import Path

import pandas as pd

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "research"))
import momentum_cash_futures_backtest as futures


def zipped_csv(text: str) -> bytes:
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        archive.writestr("sample.csv", text)
    return buffer.getvalue()


class FuturesKlineParserTests(unittest.TestCase):
    def test_legacy_headerless_usdm_layout_is_normalized_and_validated(self):
        csv = (
            "0,101871,1577836800000,1577923199999,208001969.84595,28834.200,409678760.56957,56801.329,7170.15,7189.43,7197.57,7260.43\n"
            "0,101000,1577923200000,1578009599999,209001969.84595,28934.200,410678760.56957,56901.329,7180.15,7197.57,7200.00,7280.43\n"
        )
        frame = futures.parse_kline_archive(zipped_csv(csv), "legacy-fixture")
        self.assertEqual(frame.attrs["schema_layout"], "HEADERLESS_LEGACY_UM_2020")
        self.assertEqual(frame.iloc[0]["date"], pd.Timestamp("2020-01-01", tz="UTC"))
        self.assertAlmostEqual(float(frame.iloc[0]["open"]), 7189.43)
        self.assertAlmostEqual(float(frame.iloc[0]["high"]), 7260.43)
        self.assertAlmostEqual(float(frame.iloc[0]["low"]), 7170.15)
        self.assertAlmostEqual(float(frame.iloc[0]["close"]), 7197.57)
        self.assertAlmostEqual(float(frame.iloc[0]["volume"]), 56801.329)
        self.assertAlmostEqual(float(frame.iloc[0]["quote_asset_volume"]), 409678760.56957)

    def test_standard_headerless_usdm_layout_is_normalized(self):
        csv = (
            "1577836800000,7189.43,7260.43,7170.15,7197.57,56801.329,1577923199999,409678760.56957,101871,28834.2,208001969.84595,0\n"
        )
        frame = futures.parse_kline_archive(zipped_csv(csv), "standard-fixture")
        self.assertEqual(frame.attrs["schema_layout"], "HEADERLESS_STANDARD")
        self.assertAlmostEqual(float(frame.iloc[0]["open"]), 7189.43)
        self.assertAlmostEqual(float(frame.iloc[0]["close"]), 7197.57)
        self.assertAlmostEqual(float(frame.iloc[0]["quote_asset_volume"]), 409678760.56957)

    def test_headered_usdm_layout_is_normalized(self):
        csv = (
            "open_time,open,high,low,close,volume,close_time,quote_volume,count,taker_buy_volume,taker_buy_quote_volume,ignore\n"
            "1577836800000,7189.43,7260.43,7170.15,7197.57,56801.329,1577923199999,409678760.56957,101871,28834.2,208001969.84595,0\n"
        )
        frame = futures.parse_kline_archive(zipped_csv(csv), "headered-fixture")
        self.assertEqual(frame.attrs["schema_layout"], "HEADERED_STANDARD")
        self.assertAlmostEqual(float(frame.iloc[0]["volume"]), 56801.329)
        self.assertAlmostEqual(float(frame.iloc[0]["quote_asset_volume"]), 409678760.56957)


class FundingAndMetricsTests(unittest.TestCase):
    def test_complete_eight_hour_funding_schedule_is_included_after_entry(self):
        monday = pd.Timestamp("2024-01-01T00:00:00Z")
        friday = pd.Timestamp("2024-01-05T00:00:00Z")
        times = pd.date_range(monday, monday + pd.Timedelta(hours=120), freq="8h")
        frame = pd.DataFrame({
            "time": times,
            "funding_interval_hours": 8.0,
            "last_funding_rate": 0.0001,
        })
        total, complete, count, reason = futures.funding_window(frame, monday, friday)
        self.assertTrue(complete, reason)
        self.assertEqual(count, 14)
        self.assertAlmostEqual(total, 0.0014, places=10)

    def test_missing_funding_event_fails_closed(self):
        monday = pd.Timestamp("2024-01-01T00:00:00Z")
        friday = pd.Timestamp("2024-01-05T00:00:00Z")
        times = pd.date_range(monday, monday + pd.Timedelta(hours=120), freq="8h")
        times = times.delete(4)
        frame = pd.DataFrame({
            "time": times,
            "funding_interval_hours": 8.0,
            "last_funding_rate": 0.0001,
        })
        _, complete, _, reason = futures.funding_window(frame, monday, friday)
        self.assertFalse(complete)
        self.assertEqual(reason, "FUNDING_SCHEDULE_GAP")

    def test_win_rate_uses_invested_weeks_not_cash_weeks(self):
        result = futures.extended_metrics(
            [0.0, 0.10, 0.0, -0.05],
            [False, True, False, True],
        )
        self.assertEqual(result["win_rate"], 0.5)
        self.assertEqual(result["invested_sample_count"], 2)




class OwnerUniverseAndWalkForwardTests(unittest.TestCase):
    def test_signal_uses_completed_friday_before_monday_entry(self):
        monday = pd.Timestamp("2024-01-08T00:00:00Z")
        self.assertEqual(
            futures.signal_date_for_monday(monday),
            pd.Timestamp("2024-01-05T00:00:00Z"),
        )
        self.assertEqual(
            futures.decision_cutoff_for_monday(monday),
            pd.Timestamp("2024-01-05T23:59:59.999Z"),
        )

    def test_trailing_funding_proxy_ignores_events_after_decision_cutoff(self):
        cutoff = pd.Timestamp("2024-01-06T00:00:00Z") - pd.Timedelta(milliseconds=1)
        times = pd.date_range(end=cutoff - pd.Timedelta(hours=8), periods=89, freq="8h")
        frame = pd.DataFrame({
            "time": list(times) + [cutoff + pd.Timedelta(hours=8)],
            "last_funding_rate": [0.0001] * 79 + [0.0002] * 10 + [0.50],
            "funding_interval_hours": [8.0] * 90,
        })
        result = futures.trailing_funding_proxy(frame, cutoff)
        self.assertTrue(result["complete"])
        self.assertEqual(result["points"], 89)
        self.assertAlmostEqual(result["coverage_days"], 29.3333333, places=5)
        self.assertAlmostEqual(result["proxy_cost"], 0.003, places=8)

    def test_relative_strength_gate_uses_strict_outperformance_vs_btc(self):
        qualified, rejected = futures.relative_strength_gate(
            {"ETHUSDT": 0.12, "SOLUSDT": 0.05, "LINKUSDT": -0.08},
            0.05,
        )
        self.assertEqual(qualified, ["ETHUSDT"])
        self.assertEqual(rejected, {"SOLUSDT": 0.05, "LINKUSDT": -0.08})

    def test_relative_strength_gate_rejects_all_when_benchmark_missing(self):
        qualified, rejected = futures.relative_strength_gate(
            {"ETHUSDT": 0.12, "SOLUSDT": 0.05}, None
        )
        self.assertEqual(qualified, [])
        self.assertEqual(rejected, {"ETHUSDT": 0.12, "SOLUSDT": 0.05})

    def test_deflated_sharpe_penalizes_multiple_research_trials(self):
        returns = [
            0.012 + 0.018 * (((index * 17) % 13) - 6) / 6.0
            for index in range(160)
        ]
        single = futures.deflated_sharpe_ratio(returns, 1)
        family = futures.deflated_sharpe_ratio(returns, 15)
        self.assertEqual(single["status"], "COMPUTED")
        self.assertEqual(family["status"], "COMPUTED")
        self.assertEqual(family["trial_count"], 15)
        self.assertLess(family["value"], single["value"])

    def test_futures_universe_matches_owner_specification(self):
        self.assertEqual(
            futures.ASSETS,
            ("ETHUSDT", "SOLUSDT", "BNBUSDT", "XRPUSDT",
             "DOGEUSDT", "ADAUSDT", "LINKUSDT", "AVAXUSDT"),
        )
        self.assertEqual(futures.BTC, "BTCUSDT")
        self.assertNotIn(futures.BTC, futures.ASSETS)

    def test_cash_reason_is_ma_variant_specific(self):
        monday = pd.Timestamp("2024-01-01T00:00:00Z")
        panel = [{
            "monday": monday, "friday": monday + pd.Timedelta(days=4),
            "year": 2024, "btc_ma_period": 40, "btc_bull_regime": False,
            "market_breadth_pass": True, "eligible_assets": [], "scores": {},
            "top2": [], "asset_returns": {},
            "funding_proxy_complete": {}, "funding_proxy_rejected": {},
            "funding_event_counts": {}, "funding_reasons": {},
            "exit_details": {},
        }]
        result = futures.evaluate(panel)
        reasons = result["entire_period"]["cash_reason_counts"]
        self.assertEqual(reasons["BTC_AT_OR_BELOW_SMA40"], 1)
        self.assertNotIn("BTC_AT_OR_BELOW_SMA50", reasons)

    def test_owner_gate_uses_strict_user_thresholds(self):
        passing = {
            "oos_metrics": {
                "max_drawdown": -0.299, "profit_factor": 1.501,
                "win_rate": 0.51, "sharpe_ratio": 1.21,
            },
            "dsr_z": {"value": 1.01},
            "pbo": {"value": 0.399},
        }
        self.assertEqual(futures.owner_acceptance_gate(passing)["status"], "PASS")
        boundary = {
            "oos_metrics": {
                "max_drawdown": -0.30, "profit_factor": 1.50,
                "win_rate": 0.50, "sharpe_ratio": 1.19,
            },
            "dsr_z": {"value": 1.00},
            "pbo": {"value": 0.40},
        }
        gate = futures.owner_acceptance_gate(boundary)
        self.assertEqual(gate["status"], "FAIL")
        self.assertEqual(len(gate["failed_checks"]), 6)

    def test_selected_asset_attribution_reconciles_to_portfolio_return(self):
        monday = pd.Timestamp("2024-01-01T00:00:00Z")
        base = {
            "monday": monday, "friday": monday + pd.Timedelta(days=4),
            "year": 2024, "btc_ma_period": 50,
            "btc_bull_regime": True, "signal_date": monday - pd.Timedelta(days=3),
            "decision_cutoff_utc": monday - pd.Timedelta(days=2) - pd.Timedelta(milliseconds=1),
            "btc_close_signal_date": 42000.0,
            "btc_sma_signal_date": 40000.0,
            "market_breadth_pass": True, "eligible_assets": ["ETHUSDT","SOLUSDT","BNBUSDT","XRPUSDT"],
            "scores": {"ETHUSDT": 1.2, "SOLUSDT": 0.8, "BNBUSDT": 0.1, "XRPUSDT": -0.2},
            "score_components": {
                "ETHUSDT": {"volume_z20_raw": 1.1, "rsi14_wilder_raw": 65.0,
                            "volume_z20_cross_sectional_z": 1.0, "rsi14_cross_sectional_z": 1.4,
                            "score": 1.2},
                "SOLUSDT": {"volume_z20_raw": 0.5, "rsi14_wilder_raw": 60.0,
                            "volume_z20_cross_sectional_z": 0.8, "rsi14_cross_sectional_z": 0.8,
                            "score": 0.8},
            },
            "ranked_assets": [{"symbol":"ETHUSDT","score":1.2},{"symbol":"SOLUSDT","score":0.8}],
            "top2": ["ETHUSDT", "SOLUSDT"],
            "asset_returns": {"ETHUSDT": 0.10, "SOLUSDT": 0.02},
            "funding_actual_sums": {"ETHUSDT": 0.01, "SOLUSDT": 0.0},
            "funding_actual_complete": {"ETHUSDT": False, "SOLUSDT": False},
            "funding_proxy_sums": {"ETHUSDT": 0.005, "SOLUSDT": 0.003},
            "funding_proxy_complete": {"ETHUSDT": True, "SOLUSDT": True},
            "funding_cost_used": {"ETHUSDT": 0.01, "SOLUSDT": 0.003},
            "funding_proxy_details": {"ETHUSDT": {"complete": True}, "SOLUSDT": {"complete": True}},
            "funding_proxy_rejected": {},
            "funding_event_counts": {"ETHUSDT": 3, "SOLUSDT": 3},
            "funding_reasons": {"ETHUSDT": "COMPLETE", "SOLUSDT": "COMPLETE"},
            "asset_exit_details": {"ETHUSDT": {"exit_reason":"FRIDAY_CLOSE"},
                                   "SOLUSDT": {"exit_reason":"FRIDAY_CLOSE"}},
            "above_ma20_assets": [],
        }
        second = dict(base)
        second["monday"] = monday + pd.Timedelta(days=7)
        second["friday"] = monday + pd.Timedelta(days=11)
        second["asset_returns"] = {"ETHUSDT": -0.50, "SOLUSDT": -0.30}
        second["funding_actual_sums"] = {"ETHUSDT": 0.0, "SOLUSDT": 0.0}
        second["funding_cost_used"] = {"ETHUSDT": 0.005, "SOLUSDT": 0.003}
        result = futures.evaluate([base, second])
        first = result["weekly_results"][0]
        attributed = sum(item["net_contribution"] for item in first["selected_asset_details"])
        self.assertAlmostEqual(attributed, first["net_return"], places=10)
        self.assertEqual(first["selected_asset_details"][0]["symbol"], "ETHUSDT")
        self.assertFalse(first["selected_asset_details"][0]["funding_actual_complete"])
        self.assertEqual(first["selected_asset_details"][0]["funding_cost_source"],
                         "MAX_ACTUAL_AND_TRAILING_30D_P95_ABSOLUTE_PROXY")
        self.assertEqual(first["ranked_assets"][0]["symbol"], "ETHUSDT")
        self.assertEqual(first["signal_date"], monday - pd.Timedelta(days=3))
        self.assertEqual(result["entire_period"]["drawdown_diagnostics"]["status"], "COMPUTED")
        self.assertAlmostEqual(
            result["entire_period"]["drawdown_diagnostics"]["max_drawdown"],
            result["weekly_results"][1]["net_return"], places=8
        )
        self.assertIn("ETHUSDT", result["entire_period"]["asset_contribution_summary"])
        self.assertIn("BTC_ABOVE_SELECTED_MA", result["entire_period"]["regime_segmentation"])

    def test_each_ma_variant_receives_independent_oos_report(self):
        dates = pd.date_range("2020-01-06", periods=200, freq="W-MON", tz="UTC")
        variants = {}
        for period, shift in ((40, 0.001), (50, 0.0), (60, -0.001)):
            weekly = []
            for i, monday in enumerate(dates):
                weekly.append({
                    "monday": monday, "friday": monday + pd.Timedelta(days=4),
                    "net_return": (0.01 if i % 3 else -0.012) + shift,
                    "state": "INVESTED_LONG_TOP2" if i % 2 else "CASH",
                })
            variants[str(period)] = {
                "weekly_results": weekly,
                "entire_period": {"metrics": {"max_drawdown": -0.1, "profit_factor": 1.6}},
                "year_by_year": {},
            }
        comparison = futures.ma_variant_oos_comparison(
            variants, {"status": "COMPUTED", "value": 0.2}
        )
        self.assertEqual(set(comparison), {"BTC_MA40", "BTC_MA50", "BTC_MA60"})
        for item in comparison.values():
            self.assertEqual(item["walk_forward"]["status"], "COMPUTED")
            self.assertGreater(item["walk_forward"]["oos_week_count"], 0)
            self.assertIn("max_drawdown", item["walk_forward"]["oos_metrics"])
            self.assertEqual(item["walk_forward"]["oos_drawdown_diagnostics"]["status"], "COMPUTED")
            self.assertIsInstance(item["walk_forward"]["oos_asset_contribution_summary"], dict)
            self.assertIn("owner_acceptance_gate", item)


class RiskExitAndPboTests(unittest.TestCase):
    def _daily_frame(self, start="2024-01-01", count=35):
        dates = pd.date_range(start, periods=count, freq="D", tz="UTC")
        return pd.DataFrame({
            "date": dates,
            "open": [100.0] * count,
            "high": [101.0] * count,
            "low": [99.0] * count,
            "close": [100.0] * count,
            "volume": [1000.0] * count,
        })

    def test_trailing_stop_uses_prior_peak_and_gap_conservative_fill(self):
        frame = self._daily_frame()
        monday, friday = frame.loc[21, "date"], frame.loc[25, "date"]
        frame.loc[21, ["open", "high", "low", "close"]] = [100.0, 105.0, 99.0, 104.0]
        frame.loc[22, ["open", "high", "low", "close"]] = [104.0, 110.0, 103.0, 108.0]
        frame.loc[23, ["open", "high", "low", "close"]] = [90.0, 95.0, 89.0, 92.0]
        result = futures.risk_adjusted_exit(frame, monday, friday)
        self.assertEqual(result["exit_reason"], "TRAILING_STOP_15PCT")
        self.assertAlmostEqual(result["stop_level"], 93.5)
        self.assertAlmostEqual(result["exit_price"], 90.0)  # gap below stop
        self.assertAlmostEqual(result["return"], -0.10)

    def test_ma20_close_break_exits_at_daily_close(self):
        frame = self._daily_frame()
        monday, friday = frame.loc[21, "date"], frame.loc[25, "date"]
        frame.loc[21, ["open", "high", "low", "close"]] = [100.0, 101.0, 98.0, 99.0]
        result = futures.risk_adjusted_exit(frame, monday, friday)
        self.assertEqual(result["exit_reason"], "DAILY_CLOSE_BELOW_MA20")
        self.assertEqual(result["exit_price"], 99.0)
        self.assertAlmostEqual(result["return"], -0.01, places=12)


    def test_asset_trend_confirmation_requires_close_above_rising_ma20(self):
        rising = self._daily_frame(count=40)
        rising["close"] = [80.0 + i for i in range(40)]
        asof = rising.loc[39, "date"]
        self.assertTrue(futures.asset_trend_confirmed(rising, asof))

        falling = self._daily_frame(count=40)
        falling["close"] = [120.0 - i for i in range(40)]
        self.assertFalse(futures.asset_trend_confirmed(falling, asof))


    def test_market_breadth_requires_five_of_eight_above_ma20(self):
        dates = pd.date_range("2024-01-01", periods=25, freq="D", tz="UTC")
        frames = {}
        for i in range(8):
            closes = [100.0] * 25
            ma = [99.0 if i < 5 else 101.0] * 25
            frames[f"A{i}"] = pd.DataFrame({
                "date": dates, "close": closes, "sma20": ma,
            })
        asof = dates[-1]
        above = futures.market_breadth_assets(frames, asof)
        self.assertEqual(len(above), 5)
        self.assertTrue(all(x in above for x in ["A0", "A1", "A2", "A3", "A4"]))

    def test_cscv_pbo_builds_70_splits_and_a_weekly_return_matrix(self):
        dates = pd.date_range("2020-01-06", periods=80, freq="W-MON", tz="UTC")
        variants = {}
        for name, shift in (("BTC_MA40", 0.001), ("BTC_MA50", 0.0), ("BTC_MA60", -0.001)):
            rows = []
            for i, week in enumerate(dates):
                value = 0.01 * ((-1.0) ** i) + shift
                rows.append({"monday": week, "net_return": value})
            variants[name] = rows
        result = futures.cscv_pbo(variants, n_blocks=8)
        self.assertEqual(result["status"], "COMPUTED")
        self.assertEqual(result["split_count"], 70)
        self.assertEqual(len(result["weekly_return_matrix"]), 80)
        self.assertGreaterEqual(result["value"], 0.0)
        self.assertLessEqual(result["value"], 1.0)


if __name__ == "__main__":
    unittest.main()
