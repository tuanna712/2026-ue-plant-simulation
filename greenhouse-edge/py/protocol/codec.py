"""Encode messages to ZeroMQ multipart frames and back.

Wire format, always 4 parts:
    [type (ASCII), header (msgpack map), blob0 (bytes), blob1 (bytes)]
The header always carries "schema_version". Bump SCHEMA_VERSION on any
change to field names, types or meaning, and update SimBridge at the same time.
"""

from __future__ import annotations

from collections.abc import Sequence

import msgpack

from protocol.messages import MESSAGE_TYPES, Message, ProtocolError

SCHEMA_VERSION = 1
NUM_PARTS = 4


def encode(msg: Message) -> list[bytes]:
    header = {"schema_version": SCHEMA_VERSION, **msg.to_header()}
    blob0, blob1 = msg.to_blobs()
    return [
        msg.TYPE.encode("ascii"),
        msgpack.packb(header, use_bin_type=True),
        bytes(blob0),
        bytes(blob1),
    ]


def decode(parts: Sequence[bytes]) -> Message:
    if len(parts) != NUM_PARTS:
        raise ProtocolError(f"expected {NUM_PARTS} parts, got {len(parts)}")
    raw_type, raw_header, blob0, blob1 = (bytes(p) for p in parts)

    try:
        type_name = raw_type.decode("ascii")
    except UnicodeDecodeError as e:
        raise ProtocolError("message type is not ASCII") from e
    cls = MESSAGE_TYPES.get(type_name)
    if cls is None:
        raise ProtocolError(f"unknown message type {type_name!r}")

    try:
        header = msgpack.unpackb(raw_header, raw=False)
    except Exception as e:  # msgpack raises several unrelated exception types
        raise ProtocolError(f"{type_name}: header is not valid msgpack") from e
    if not isinstance(header, dict):
        raise ProtocolError(f"{type_name}: header must be a map")

    version = header.get("schema_version")
    if version != SCHEMA_VERSION:
        raise ProtocolError(
            f"{type_name}: schema_version {version!r} does not match {SCHEMA_VERSION}"
        )

    try:
        return cls.from_wire(header, (blob0, blob1))
    except ProtocolError:
        raise
    except (KeyError, TypeError, ValueError, IndexError) as e:
        raise ProtocolError(f"{type_name}: invalid header: {e!r}") from e
