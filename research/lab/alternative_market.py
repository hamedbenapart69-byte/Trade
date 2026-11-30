"""Alternative-market acquisition: OKX spot candles mapped to the fixed nine-asset universe."""
from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor
from datetime import datetime, timezone

from .data import fetch_instrument
from .preregistration import UNIVERSE

SPOT_INSTRUMENTS = {
    canonical: canonical.removesuffix("-SWAP")
    for canonical in UNIVERSE
}


def fetch_spot_universe(start_ms: int, end_ms: int) -> dict:
    if start_ms >= end_ms:
        raise ValueError("invalid_spot_time_range")
    def fetch_one(item: tuple[str, str]) -> tuple[str, list[dict]]:
        canonical, spot_inst_id = item
        return canonical, fetch_instrument(spot_inst_id, start_ms, end_ms)
    with ThreadPoolExecutor(max_workers=min(8, len(SPOT_INSTRUMENTS))) as executor:
        instruments = dict(executor.map(fetch_one, SPOT_INSTRUMENTS.items()))
    return {
        "artifact_type": "cfss_research_ohlcv_v1",
        "classification": "RESEARCH_ONLY",
        "provider": "OKX_PUBLIC_SPOT_MARKET_DATA",
        "bar": "1H",
        "start_ms": start_ms,
        "end_ms": end_ms,
        "retrieved_at_utc": datetime.now(timezone.utc).isoformat(),
        "market_type": "SPOT",
        "instrument_mapping": SPOT_INSTRUMENTS,
        "instruments": instruments,
    }
