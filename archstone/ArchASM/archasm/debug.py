"""DWARF32 v4 compilation units for the assembly entities we can describe."""
from dataclasses import dataclass
import re

from .native import Error


def scalar_type(name, address_bytes):
    """Return a base type's DW_ATE encoding and width, or a void pointer."""
    if name == "ptr":
        return None, address_bytes
    if not re.fullmatch(r"[ui](8|16|32|64)", name):
        raise Error(f"unknown debug scalar type {name}")
    return (0x05 if name[0] == "i" else 0x07), int(name[1:]) // 8


def uleb(value):
    result = bytearray()
    while value >= 128:
        result.append((value & 127) | 128)
        value >>= 7
    result.append(value)
    return result


def cstring(text):
    if "\0" in text:
        raise Error("NUL in DWARF name")
    return text.encode("utf-8") + b"\0"


@dataclass(frozen=True)
class Fixup:
    offset: int
    section: str
    width: int
    addend: int


class DebugSection:
    def __init__(self, endian):
        self.data = bytearray()
        self.fixups = []
        self.endian = endian

    def fixed(self, value, width):
        self.data.extend(value.to_bytes(width, self.endian))

    def reference(self, section, width, addend=0):
        self.fixups.append(Fixup(len(self.data), section, width, addend))
        self.data.extend(bytes(width))


# DWARF tags, attributes and forms used below.
COMPILE_UNIT, SUBPROGRAM, VARIABLE = 0x11, 0x2e, 0x34
BASE_TYPE, POINTER_TYPE = 0x24, 0x0f
NAME, PRODUCER, LANGUAGE = 0x03, 0x25, 0x13
STMT_LIST, RANGES = 0x10, 0x55
LOW_PC, HIGH_PC = 0x11, 0x12
EXTERNAL, LOCATION, TYPE, ENCODING, BYTE_SIZE = 0x3f, 0x02, 0x49, 0x3e, 0x0b
STRING, ADDR, FLAG, DATA1, DATA2, DATA4, SEC_OFFSET, EXPRLOC, REF4 = (
    0x08, 0x01, 0x0c, 0x0b, 0x05, 0x06, 0x17, 0x18, 0x13,
)


def compile_unit(name, address_bytes, endian, has_lines, ranges, functions, variables):
    """Write .debug_abbrev/.debug_info and optional .debug_ranges.

    Addresses target section anchors plus offsets, so symbol interposition
    cannot change the program or storage described by a DIE. Section offsets
    are also fixups: a linker may concatenate units from different objects.
    """
    abbrev, info, range_list = (DebugSection(endian) for _ in range(3))

    def abbreviation(code, tag, children, *attributes):
        abbrev.data.extend(uleb(code) + uleb(tag))
        abbrev.data.append(children)
        for attribute, form in attributes:
            abbrev.data.extend(uleb(attribute) + uleb(form))
        abbrev.data.extend(b"\0\0")

    attributes = [(NAME, STRING), (PRODUCER, STRING), (LANGUAGE, DATA2)]
    if has_lines:
        attributes.append((STMT_LIST, SEC_OFFSET))
    if ranges:
        attributes.extend(((LOW_PC, ADDR), (RANGES, SEC_OFFSET)))
    abbreviation(1, COMPILE_UNIT, True, *attributes)
    abbreviation(2, SUBPROGRAM, False, (NAME, STRING), (EXTERNAL, FLAG),
                 (LOW_PC, ADDR), (HIGH_PC, DATA4))
    abbreviation(3, VARIABLE, False, (NAME, STRING), (EXTERNAL, FLAG),
                 (TYPE, REF4), (LOCATION, EXPRLOC))
    abbreviation(4, BASE_TYPE, False, (NAME, STRING), (ENCODING, DATA1), (BYTE_SIZE, DATA1))
    abbreviation(5, POINTER_TYPE, False, (BYTE_SIZE, DATA1))
    abbrev.data.append(0)

    info.fixed(0, 4)  # Unit length, patched below.
    info.fixed(4, 2)
    info.reference(".debug_abbrev", 4)
    info.fixed(address_bytes, 1)
    info.data.extend(uleb(1) + cstring(name) + cstring("ArchASM"))
    info.fixed(0x8001, 2)  # DW_LANG_Mips_Assembler, also used by GNU as on other ISAs.
    if has_lines:
        info.reference(".debug_line", 4)
    if ranges:
        info.fixed(0, address_bytes)  # Range entries are relative to a zero CU base.
        info.reference(".debug_ranges", 4)
        for section, start, end in ranges:
            range_list.reference(section, address_bytes, start)
            range_list.reference(section, address_bytes, end)
        range_list.data.extend(bytes(2 * address_bytes))

    type_offsets = {}
    for symbol, type_name in variables:
        if type_name in type_offsets:
            continue
        type_offsets[type_name] = len(info.data)
        encoding, width = scalar_type(type_name, address_bytes)
        if encoding is None:
            info.data.extend(uleb(5))
        else:
            info.data.extend(uleb(4) + cstring(type_name))
            info.fixed(encoding, 1)
        info.fixed(width, 1)

    for symbol in functions:
        info.data.extend(uleb(2) + cstring(symbol.name))
        info.fixed(bool(symbol.binding), 1)
        info.reference(symbol.section, address_bytes, symbol.value)
        info.fixed(symbol.size, 4)
    for symbol, type_name in variables:
        info.data.extend(uleb(3) + cstring(symbol.name))
        info.fixed(bool(symbol.binding), 1)
        info.fixed(type_offsets[type_name], 4)
        info.data.extend(uleb(address_bytes + 1))
        info.data.append(0x03)  # DW_OP_addr.
        info.reference(symbol.section, address_bytes, symbol.value)
    info.data.append(0)  # End of compilation unit children.
    info.data[:4] = (len(info.data) - 4).to_bytes(4, endian)

    sections = {".debug_abbrev": abbrev, ".debug_info": info}
    if ranges:
        sections[".debug_ranges"] = range_list
    return sections
