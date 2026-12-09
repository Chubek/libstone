"""Consumer request API for DomSLEIGH."""
from __future__ import annotations

from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

from .serialize_json import dumps as json_dumps, to_data
from .sleigh import Formats, Items, Processors, load_processor


@dataclass
class RequestResult:
    processor: str
    format: Formats = Formats.JSON
    data: dict[str, Any] = field(default_factory=dict)
    metadata: dict[str, Any] = field(default_factory=dict)

    def to_dict(self) -> dict[str, Any]:
        return {
            "processor": self.processor,
            "data": to_data(self.data),
            "metadata": to_data(self.metadata),
        }

    def dumps(self, *, format: Formats | str | None = None, **kwargs: Any) -> str:
        fmt = _format(format or self.format)
        if fmt == Formats.DICT:
            return repr(self.to_dict())
        if fmt in {Formats.JSON, Formats.PCPS, Formats.PDPS}:
            return json_dumps(self.to_dict(), indent=kwargs.pop("indent", 2), **kwargs)
        if fmt == Formats.YAML:
            from .serialize_yaml import dumps

            return dumps(self.to_dict(), sort_keys=False, **kwargs)
        raise ValueError(f"unsupported request output format: {fmt}")

    def dump_to_file(self, path: str | Path, *, format: Formats | str | None = None, **kwargs: Any) -> Path:
        target = Path(path)
        target.write_text(self.dumps(format=format, **kwargs), encoding="utf-8")
        return target

    def map_to_memory(self, space: str, data: bytes | bytearray, *, offset: int = 0) -> dict[str, Any]:
        mapping = {"space": space, "offset": offset, "size": len(data), "data": bytes(data).hex()}
        self.metadata.setdefault("memory_maps", []).append(mapping)
        return mapping


class RequestBuilder:
    def __init__(self, processor: Processors | str | Path, *, variant: str | None = None):
        self.processor = processor
        self.variant = variant
        self.output_format = Formats.JSON
        self.items: list[Items] = []
        self.strict = False

    def __enter__(self) -> "RequestBuilder":
        return self

    def __exit__(self, exc_type: object, exc: object, tb: object) -> None:
        return None

    def set_output_format(self, format: Formats | str) -> "RequestBuilder":
        self.output_format = _format(format)
        return self

    def add_output_item(self, item: Items | str) -> "RequestBuilder":
        parsed = _item(item)
        if parsed not in self.items:
            self.items.append(parsed)
        return self

    def set_strict(self, strict: bool = True) -> "RequestBuilder":
        self.strict = strict
        return self

    def run(self) -> RequestResult:
        requested = self.items or [Items.PCPS, Items.PDPS]
        needs_rich = any(item in _RICH_ITEMS for item in requested)
        bundle = load_processor(self.processor, variant=self.variant, rich=needs_rich, strict=self.strict)
        control = bundle.control_plane()
        data_plane = bundle.data_plane() if needs_rich and bundle.richspec is not None else None

        output: dict[str, Any] = {}
        for item in requested:
            if item == Items.ISA:
                output[item.value] = {
                    "name": bundle.architecture.name,
                    "processor": bundle.architecture.processor,
                    "family": bundle.architecture.metadata.get("family"),
                    "endian": control.endian,
                    "alignment": control.alignment,
                }
            elif item in {Items.REGISTER_SET, Items.REGISTERS}:
                output[item.value] = control.registers
            elif item == Items.SPACES:
                output[item.value] = control.spaces
            elif item == Items.CONTEXTS:
                output[item.value] = control.contexts
            elif item == Items.PCPS:
                output[item.value] = control
            elif item == Items.PDPS:
                output[item.value] = data_plane
            elif item == Items.PSPEC:
                output[item.value] = bundle.architecture.pspec
            elif item == Items.CSPEC:
                output[item.value] = bundle.architecture.cspec
            elif item == Items.SLASPEC:
                output[item.value] = bundle.architecture.slaspec
            elif data_plane is not None:
                _fill_data_plane_item(output, item, data_plane)
            else:
                output[item.value] = []

        return RequestResult(
            processor=bundle.architecture.name,
            format=self.output_format,
            data=output,
            metadata={
                "sources": list(bundle.architecture.sources),
                "load_errors": bundle.architecture.metadata.get("load_errors", []),
            },
        )


def _fill_data_plane_item(output: dict[str, Any], item: Items, data_plane: Any) -> None:
    if item in {Items.MNEMONIC, Items.MNEMONICS}:
        output[item.value] = data_plane.mnemonics()
    elif item in {Items.OPCODE, Items.OPCODES}:
        output[item.value] = data_plane.opcode_patterns()
    elif item == Items.SEMANTICS:
        output[item.value] = [
            {
                "table": getattr(ctor, "table_name", ""),
                "mnemonic": getattr(ctor, "mnemonic", None),
                "semantics": getattr(ctor, "semantics", []),
            }
            for ctor in data_plane.constructors
        ]
    elif item == Items.TOKENS:
        output[item.value] = data_plane.tokens
    elif item == Items.CONSTRUCTORS:
        output[item.value] = data_plane.constructors
    elif item == Items.MACROS:
        output[item.value] = data_plane.macros


def _format(value: Formats | str) -> Formats:
    if isinstance(value, Formats):
        return value
    return Formats(str(value).lower())


def _item(value: Items | str) -> Items:
    if isinstance(value, Items):
        return value
    text = str(value).lower()
    for item in Items:
        if item.value == text or item.name.lower() == text:
            return item
    raise ValueError(f"unknown DomSLEIGH request item: {value}")


_RICH_ITEMS = {
    Items.OPCODES, Items.OPCODE, Items.MNEMONIC, Items.MNEMONICS,
    Items.SEMANTICS, Items.TOKENS, Items.CONSTRUCTORS, Items.MACROS,
    Items.PDPS,
}

__all__ = ["RequestBuilder", "RequestResult"]
