"""Golden files pin the wire format shared with SimBridge (C++). Regenerate with tools/write_protocol_golden.py."""

from __future__ import annotations

from pathlib import Path

import pytest
from write_protocol_golden import DEFAULT_OUT, golden_bytes, pack_parts, samples, unpack_parts

from protocol.codec import decode, encode
from protocol.messages import MESSAGE_TYPES

HINT = "wire format changed: run `uv run python tools/write_protocol_golden.py` and rebuild SimBridge tests"


@pytest.mark.parametrize("name", sorted(samples()))
def test_golden_file_matches_fresh_encode(name: str) -> None:
    path = DEFAULT_OUT / f"{name}.bin"
    assert path.exists(), f"missing {path}; {HINT}"
    assert path.read_bytes() == golden_bytes(samples()[name]), HINT


@pytest.mark.parametrize("name", sorted(samples()))
def test_golden_file_decodes_and_reencodes_identically(name: str) -> None:
    data = (DEFAULT_OUT / f"{name}.bin").read_bytes()
    parts = unpack_parts(data)
    assert len(parts) == 4
    assert pack_parts(encode(decode(parts))) == data


def test_every_message_type_has_a_golden_file() -> None:
    covered = {decode(unpack_parts(p.read_bytes())).TYPE for p in DEFAULT_OUT.glob("*.bin")}
    assert covered == set(MESSAGE_TYPES)


def test_no_stale_golden_files() -> None:
    assert {p.stem for p in DEFAULT_OUT.glob("*.bin")} == set(samples()), HINT


def _forms(data: bytes, pos: int, seen: set[str]) -> int:
    """Walk one msgpack value at pos, add its format names to seen, return the position after it."""
    b = data[pos]
    if b <= 0x7F:
        seen.add("fixint")
        return pos + 1
    if 0x80 <= b <= 0x8F or b == 0xDE:
        n, pos = (b & 0x0F, pos + 1) if b <= 0x8F else (int.from_bytes(data[pos + 1 : pos + 3], "big"), pos + 3)
        seen.add("fixmap" if b <= 0x8F else "map16")
        for _ in range(2 * n):
            pos = _forms(data, pos, seen)
        return pos
    if 0x90 <= b <= 0x9F or b == 0xDC:
        n, pos = (b & 0x0F, pos + 1) if b <= 0x9F else (int.from_bytes(data[pos + 1 : pos + 3], "big"), pos + 3)
        seen.add("fixarray" if b <= 0x9F else "array16")
        for _ in range(n):
            pos = _forms(data, pos, seen)
        return pos
    if 0xA0 <= b <= 0xBF:
        seen.add("fixstr")
        return pos + 1 + (b & 0x1F)
    simple = {0xC0: ("nil", 1), 0xC2: ("false", 1), 0xC3: ("true", 1), 0xCB: ("float64", 9),
              0xCC: ("uint8", 2), 0xCD: ("uint16", 3), 0xCE: ("uint32", 5)}
    if b in simple:
        name, size = simple[b]
        seen.add(name)
        return pos + size
    if b == 0xD9:
        seen.add("str8")
        return pos + 2 + data[pos + 1]
    raise AssertionError(f"msgpack format 0x{b:02x} at {pos} is not one the C++ codec supports")


def test_headers_use_only_supported_msgpack_forms_and_cover_them() -> None:
    seen: set[str] = set()
    for name in samples():
        header = unpack_parts((DEFAULT_OUT / f"{name}.bin").read_bytes())[1]
        assert _forms(header, 0, seen) == len(header)
    assert seen == {"fixint", "fixmap", "fixarray", "array16", "fixstr", "str8", "nil", "false", "true",
                    "float64", "uint8", "uint16", "uint32"}


def test_unpack_parts_rejects_truncated_data() -> None:
    data = pack_parts([b"ack", b"\x80", b"", b""])
    with pytest.raises(ValueError):
        unpack_parts(data[:-1] + b"\x05")
    with pytest.raises(ValueError):
        unpack_parts(data[:2])
