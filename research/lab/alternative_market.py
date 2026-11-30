"""Alternative-market acquisition: same-venue OKX spot reference, never conflated with swaps."""
from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor
from datetime import datetime, timezone

from .data import fetch_instrument
from .preregistration import UNIVERSE

# Canonical identity remains the frozen futures universe; the market instrument
# is explicitly mapped to its spot pair and is never represented as a SWAP.
SPOT_INSTRUMENTS = {
    canonical: canonical.removesuffix("-SWAP")
    for canonical in UNIVERSE
}


def fetch_spot_universe(start_ms: int, end_ms: int) -> dict:
    if start_ms >= end_ms:
        raise ValueError("invalid_spot_time_range")

    def fetch_one(item: tuple[str, str]) -> tuple[str, list[dict], str | None]:
        canonical, spot_inst_id = item
        try:
            rows = fetch_instrument(
                spot_inst_id, start_ms, end_ms, market_type="SPOT"
            )
            return canonical, rows, None
        except Exception as exc:  # preserve per-asset failure evidence
            return canonical, [], f"{type(exc).__name__}:{str(exc)[:300]}"

    with ThreadPoolExecutor(max_workers=min(8, len(SPOT_INSTRUMENTS))) as executor:
        fetched = list(executor.map(fetch_one, SPOT_INSTRUMENTS.items()))

    instruments = {canonical: rows for canonical, rows, _ in fetched}
    errors = {
        canonical: error
        for canonical, _, error in fetched
        if error is not None
    }
    return {
        "artifact_type": "cfss_research_ohlcv_v1",
        "classification": "RESEARCH_ONLY",
        "provider": "OKX_PUBLIC_SPOT_MARKET_DATA",
        "market_type": "SPOT",
        "venue": "OKX",
        "bar": "1H",
        "start_ms": start_ms,
        "end_ms": end_ms,
        "retrieved_at_utc": datetime.now(timezone.utc).isoformat(),
        "instrument_mapping": SPOT_INSTRUMENTS,
        "fetch_errors": errors,
        "instruments": instruments,
    }
