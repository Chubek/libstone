"""Code-item payloads whose sizes depend on fields in their headers.

The fixed-width ArchML codec handles the referring instructions. This module
works on little-endian method code bytes; it does not resolve references to
payloads, check branch destinations, or infer the enclosing method's types.
"""

from dataclasses import dataclass
from struct import Struct, error as StructError, pack, unpack_from

from archml.diagnostics import ArchMLError


_PACKED = 0x0100
_SPARSE = 0x0200
_ARRAY = 0x0300
_SWITCH_HEADER = Struct("<HH")
_PACKED_HEADER = Struct("<HHi")
_ARRAY_HEADER = Struct("<HHI")
_ELEMENT_WIDTHS = (1, 2, 4, 8)


@dataclass(frozen=True)
class PackedSwitch:
    """Consecutive signed keys, with targets relative to the switch opcode."""

    first_key: int
    targets: tuple[int, ...]


@dataclass(frozen=True)
class SparseSwitch:
    """Strictly increasing signed keys and their switch-relative targets."""

    keys: tuple[int, ...]
    targets: tuple[int, ...]


@dataclass(frozen=True)
class FillArrayData:
    """Consecutive little-endian element bytes, excluding the final pad byte."""

    element_width: int
    data: bytes
    padding: int = 0


Payload = PackedSwitch | SparseSwitch | FillArrayData


def _validate_offset(offset: int) -> None:
    if type(offset) is not int or offset < 0 or offset % 4:
        raise ArchMLError("DEX payload byte offset must be nonnegative and four-byte aligned")


def _validate_packed(first_key: int, count: int) -> None:
    if first_key + max(count - 1, 0) > 0x7FFFFFFF:
        raise ArchMLError("DEX packed-switch keys overflow signed 32 bits")


def _validate_sparse(keys: tuple[int, ...]) -> None:
    if any(left >= right for left, right in zip(keys, keys[1:])):
        raise ArchMLError("DEX sparse-switch keys must be strictly increasing")


def _validate_element_width(width: int) -> None:
    if width not in _ELEMENT_WIDTHS:
        raise ArchMLError("DEX array payload element width must be 1, 2, 4, or 8")


def encode_payload(payload: Payload, *, offset: int = 0) -> bytes:
    """Encode one payload; offset checks placement without prepending bytes."""
    _validate_offset(offset)
    try:
        if isinstance(payload, PackedSwitch):
            count = len(payload.targets)
            _validate_packed(payload.first_key, count)
            header = _PACKED_HEADER.pack(_PACKED, count, payload.first_key)
            return header + pack(f"<{count}i", *payload.targets)
        if isinstance(payload, SparseSwitch):
            count = len(payload.keys)
            if count != len(payload.targets):
                raise ArchMLError("DEX sparse-switch keys and targets must have equal counts")
            _validate_sparse(payload.keys)
            header = _SWITCH_HEADER.pack(_SPARSE, count)
            return header + pack(f"<{count * 2}i", *payload.keys, *payload.targets)
        if isinstance(payload, FillArrayData):
            width = payload.element_width
            _validate_element_width(width)
            count, remainder = divmod(len(payload.data), width)
            if remainder:
                raise ArchMLError("DEX array payload data contains a partial element")
            if payload.padding and len(payload.data) % 2 == 0:
                raise ArchMLError("DEX array payload with even data length has no pad byte")
            pad = pack("<B", payload.padding) if len(payload.data) % 2 else b""
            return _ARRAY_HEADER.pack(_ARRAY, width, count) + payload.data + pad
    except StructError as exc:
        raise ArchMLError(f"DEX payload field out of range: {exc}") from exc
    raise ArchMLError(f"unsupported DEX payload type: {type(payload).__name__}")


def _checked_end(data: bytes, offset: int, byte_count: int) -> int:
    end = offset + byte_count
    if end > len(data):
        raise ArchMLError("truncated DEX payload")
    return end


def decode_payload(data: bytes, *, offset: int = 0) -> tuple[Payload, int]:
    """Decode at a method-relative byte offset and return the next byte offset."""
    _validate_offset(offset)
    _checked_end(data, offset, _SWITCH_HEADER.size)
    signature, count_or_width = _SWITCH_HEADER.unpack_from(data, offset)
    if signature == _PACKED:
        count = count_or_width
        end = _checked_end(data, offset, _PACKED_HEADER.size + count * 4)
        _, _, first_key = _PACKED_HEADER.unpack_from(data, offset)
        _validate_packed(first_key, count)
        targets = unpack_from(f"<{count}i", data, offset + _PACKED_HEADER.size)
        return PackedSwitch(first_key, targets), end
    if signature == _SPARSE:
        count = count_or_width
        end = _checked_end(data, offset, _SWITCH_HEADER.size + count * 8)
        words = unpack_from(f"<{count * 2}i", data, offset + _SWITCH_HEADER.size)
        keys, targets = words[:count], words[count:]
        _validate_sparse(keys)
        return SparseSwitch(keys, targets), end
    if signature == _ARRAY:
        _checked_end(data, offset, _ARRAY_HEADER.size)
        _, width, count = _ARRAY_HEADER.unpack_from(data, offset)
        _validate_element_width(width)
        data_start = offset + _ARRAY_HEADER.size
        data_size = width * count
        pad_size = data_size % 2
        end = _checked_end(data, data_start, data_size + pad_size)
        values = bytes(data[data_start:end - pad_size])
        padding = data[end - 1] if pad_size else 0
        return FillArrayData(width, values, padding), end
    raise ArchMLError(f"unknown DEX payload signature 0x{signature:04x}")
