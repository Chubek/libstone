"""Public, in-process Python API for the ArchML compiler and runtime.

ArchDBs are ordinary dictionaries with the documented ArchDB schema. Use
``Target`` for instruction and program assembly, codecs, and execution;
``MachineState`` includes registers, scalars, stacks, and memory. IR generation
is owned by ArchBE (see :mod:`archbe.sdk`); the former :mod:`archml.irgen.api` remains a compatibility facade.
"""

import json
from pathlib import Path

from .c99 import generate_codec
from .c99_emulator import generate_emulator, generate_emulator_header
from .compiler import compile_file
from .database import dumps as dump_database
from .database import load as load_database
from .database import loads as parse_database
from .database import save as save_database
from .diagnostics import ArchMLError, Location
from .frontend import parse
from .runtime import MachineState, Target
from .database import (_operand_register_range as operand_register_range,
                       _object as json_object, _invalid_constant as reject_json_constant)
from .semantics import compile_semantics
from .ir_model import descriptors as instruction_descriptors, NUMERIC as _NUMERIC
NUMERIC_OPERAND_KINDS = frozenset(_NUMERIC)


def parse_source(source: str, filename: str = "<source>") -> dict:
    """Parse source text without resolving imports or compiling the result."""
    return parse(source, filename)


def validate_source(path, *, parameters=None, features=None) -> None:
    """Validate an architecture and its imports with the compilation checks."""
    compile_file(path, parameters=parameters, features=features)


def validate_database(db: dict) -> None:
    """Raise :class:`ArchMLError` if a database cannot be serialized as ArchDB."""
    dump_database(db)


def inspect_database(db: dict) -> dict:
    """Return a validated, detached, structured view of the entire ArchDB."""
    return json.loads(dump_database(db))


def standard_spec_entry_points(root=None):
    """Discover complete architecture specs, excluding imported modules."""
    directory = Path(root) if root is not None else Path(__file__).resolve().parents[1] / "stdspec"
    if not directory.is_dir():
        raise ArchMLError(f"standard specification directory not found: {directory}")
    entries = []
    for path in sorted(directory.rglob("*.arch")):
        try:
            source = path.read_text(encoding="utf-8")
        except (OSError, UnicodeError) as exc:
            raise ArchMLError(f"cannot read standard specification {path}: {exc}") from exc
        if parse_source(source, str(path))["kind"] == "architecture":
            entries.append(path)
    if not entries:
        raise ArchMLError(f"no standard specification entry points found in {directory}")
    return tuple(entries)


_EXPORTS = {
    item.__name__: item
    for item in (
        ArchMLError, Location, MachineState, Target, compile_file, parse_source,
        validate_source, validate_database, inspect_database,
        generate_codec, generate_emulator, generate_emulator_header,
        standard_spec_entry_points, compile_semantics,
    )
}
_EXPORTS.update(
    operand_register_range=operand_register_range,
    json_object=json_object,
    reject_json_constant=reject_json_constant,
    instruction_descriptors=instruction_descriptors,
    NUMERIC_OPERAND_KINDS=NUMERIC_OPERAND_KINDS,
    dump_database=dump_database,
    load_database=load_database,
    parse_database=parse_database,
    save_database=save_database,
)


def exports() -> tuple[str, ...]:
    """List names available through :func:`get_export` and :func:`dispatch`."""
    return tuple(sorted(_EXPORTS))


def get_export(name: str):
    """Return a documented API export by name (not an arbitrary Python symbol)."""
    try:
        return _EXPORTS[name]
    except (KeyError, TypeError):
        raise ArchMLError(f"unknown ArchML API export {name!r}") from None


def dispatch(name: str, /, *args, **kwargs):
    """Call a public API export; positional and keyword arguments are unchanged."""
    operation = get_export(name)
    if not callable(operation):
        raise ArchMLError(f"ArchML API export {name!r} is not callable")
    return operation(*args, **kwargs)


__all__ = [*exports(), "exports", "get_export", "dispatch"]
