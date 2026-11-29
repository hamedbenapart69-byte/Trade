import pytest

from research.universe_screen import is_compatible_public_derivative


@pytest.mark.parametrize(
    "provider_id",
    ["okx", "kucoin", "binance_vision"],
)
def test_accepts_usdt_linear_perpetual_with_field_level_availability(provider_id):
    instrument = {
        "instrument_id": "AVAX-USDT-SWAP",
        "base": "AVAX",
        "quote": "USDT",
        "settle": "USDT",
        "contract_type": "linear_perpetual",
        "provider_id": provider_id,
        "availability": {
            "ohlcv": "AVAILABLE",
            "funding": "AVAILABLE",
            "open_interest": "PARTIAL",
        },
    }

    assert is_compatible_public_derivative(instrument) is True


@pytest.mark.parametrize(
    "override",
    [
        {"instrument_id": "BTC-USDT-SWAP"},
        {"base": "BTC"},
        {"quote": "USD"},
        {"settle": "USDC"},
        {"contract_type": "inverse_perpetual"},
        {"provider_id": ""},
    ],
)
def test_rejects_incompatible_or_unattributed_contract(override):
    instrument = {
        "instrument_id": "AVAX-USDT-SWAP",
        "base": "AVAX",
        "quote": "USDT",
        "settle": "USDT",
        "contract_type": "linear_perpetual",
        "provider_id": "kucoin",
        "availability": {
            "ohlcv": "AVAILABLE",
            "funding": "AVAILABLE",
            "open_interest": "PARTIAL",
        },
    }
    instrument.update(override)

    assert is_compatible_public_derivative(instrument) is False
