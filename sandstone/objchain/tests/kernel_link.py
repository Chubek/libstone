#!/usr/bin/env python3
"""Verify the native kernel plugin with: python3 tests/kernel_link.py OBJCHAIN CC PLUGIN."""

import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile


SOURCES = {
    "boot entry": """
        extern int kernel_lib_step(void);
        extern const unsigned char kernel_marker[];
        const unsigned char *volatile kernel_pointer
            __attribute__((section(".data.boot"))) = kernel_marker + 3;
        const unsigned char init_first
            __attribute__((section(".initcall.entries"))) = 1;
        int boot_entry(void) __attribute__((section(".text.boot")));
        int boot_entry(void) { return kernel_lib_step() + *kernel_pointer; }
    """,
    "init order": """
        const unsigned char init_second
            __attribute__((section(".initcall.entries"))) = 2;
    """,
    "dispatch": """
        extern int kernel_tail(void);
        int kernel_lib_step(void) { return kernel_tail(); }
    """,
    "marker": "const unsigned char kernel_marker[] = {0, 1, 2, 3, 4};",
    "tail": "int kernel_tail(void) { return 7; }",
    "unused": "int kernel_unused(void) { return 8; }",
}

SCRIPT = """
    ENTRY(phys_boot_entry)
    PHDRS {{
        text PT_LOAD FLAGS(5);
        data PT_LOAD FLAGS(6);
        note PT_NOTE FLAGS(0);
    }}
    KERNEL_OFFSET = {kernel_offset:#x};
    SECTIONS {{
        . = KERNEL_OFFSET + 0x01000000;
        __kernel_start = .;
        phys_boot_entry = ABSOLUTE(boot_entry - KERNEL_OFFSET);
        .text : AT(ADDR(.text) - KERNEL_OFFSET) {{
            __text_start = .;
            KEEP(*(.text.boot)) *(.text .text.*)
        }} :text
        .rodata : AT(ADDR(.rodata) - KERNEL_OFFSET) {{ *(.rodata .rodata.*) }} :text
        .notes : AT(ADDR(.notes) - KERNEL_OFFSET) {{ KEEP(*(.note.gnu.build-id)) }} :text :note
        . = ALIGN(CONSTANT(MAXPAGESIZE));
        .initcalls : AT(ADDR(.initcalls) - KERNEL_OFFSET) {{
            __initcalls_start = .;
            KEEP(*(.initcall.entries))
            __initcalls_end = .;
        }} :data
        .data : AT(ADDR(.data) - KERNEL_OFFSET) {{ *(.data .data.*) }} :data
        /DISCARD/ : {{ *(.comment .note.GNU-stack .note.gnu.property) }}
    }}
    ASSERT(SIZEOF(.initcalls) == 2, "wrong initcall table size")
"""


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def run(cwd, *args, check=True):
    result = subprocess.run(
        [os.fspath(arg) for arg in args],
        cwd=cwd,
        env=dict(os.environ, LC_ALL="C"),
        capture_output=True,
        text=True,
        errors="replace",
        timeout=30,
    )
    if check:
        require(result.returncode == 0,
                f"{args!r}: exit {result.returncode}\n{result.stdout}{result.stderr}")
    return result


def compiler_tool(cwd, cc, name):
    result = run(cwd, cc, f"-print-prog-name={name}", check=False)
    return shutil.which(result.stdout.strip()) if result.returncode == 0 else None


def find_gnu_ld(cwd, cc):
    candidates = (
        compiler_tool(cwd, cc, "ld.bfd"),
        compiler_tool(cwd, cc, "ld"),
        shutil.which("ld.bfd"),
        shutil.which("ld"),
    )
    for candidate in dict.fromkeys(candidates):
        if candidate:
            version = run(cwd, candidate, "--version", check=False)
            if version.returncode == 0 and version.stdout.startswith("GNU ld"):
                probe = run(cwd, candidate, "-r", "-o", "probe.o", "boot entry.o", check=False)
                if probe.returncode == 0:
                    return Path(candidate).resolve()
    return None


def symbols(cwd, readelf, file):
    result = {}
    for line in run(cwd, readelf, "-sW", file).stdout.splitlines():
        fields = line.split()
        if len(fields) >= 8 and fields[0].endswith(":") and fields[0][:-1].isdigit():
            result[fields[7]] = (int(fields[1], 16), fields[6])
    return result


def section(table, name):
    match = re.search(rf"^\s*\[\s*\d+\]\s+{re.escape(name)}\s+\S+\s+"
                      r"([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s", table, re.MULTILINE)
    require(match, f"missing section {name}\n{table}")
    return tuple(int(field, 16) for field in match.groups())


def compile_sources(cwd, cc):
    for name, source in SOURCES.items():
        (cwd / f"{name}.c").write_text(source, encoding="utf-8")
        run(cwd, cc, "-c", "-ffreestanding", "-fno-pie", "-fno-stack-protector",
            "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
            name + ".c", "-o", name + ".o")


def create_archives(cwd, ar):
    (cwd / "kernel libs").mkdir()
    built_in = "kernel libs/built-in.a"
    early_lib = "kernel libs/early.a"
    late_lib = "kernel libs/late.a"
    run(cwd, ar, "rcSTP", built_in, "boot entry.o", "init order.o")
    run(cwd, ar, "rcsTP", early_lib, "tail.o", "unused.o")
    run(cwd, ar, "rcsTP", late_lib, "dispatch.o", "marker.o")
    return built_in, early_lib, late_lib


def verify_partial(cwd, readelf, partial):
    header = run(cwd, readelf, "-hW", partial).stdout
    require(re.search(r"Type:\s+REL\b", header), header)
    partial_symbols = symbols(cwd, readelf, partial)
    for name in ("boot_entry", "init_second", "kernel_lib_step", "kernel_tail", "kernel_marker"):
        require(name in partial_symbols and partial_symbols[name][1] != "UND",
                f"{partial}: expected a definition of {name}")
    require("kernel_unused" not in partial_symbols, f"{partial}: extracted unused library member")
    partial_relocs = run(cwd, readelf, "-rW", partial).stdout
    for name in ("kernel_tail", "kernel_marker"):
        require(re.search(rf"\b{name}\b", partial_relocs), partial_relocs)


def verify_image(cwd, readelf, image, kernel_offset, native):
    header = run(cwd, readelf, "-hW", image).stdout
    entry = re.search(r"Entry point address:\s+(0x[0-9a-fA-F]+)", header)
    require(re.search(r"Type:\s+EXEC\b", header) and entry, header)
    symbol_table = symbols(cwd, readelf, image)
    final = {name: address for name, (address, index) in symbol_table.items()
             if index != "UND"}
    require(int(entry[1], 16) == final["phys_boot_entry"] == final["boot_entry"] - kernel_offset,
            "entry did not follow the scripted physical entry symbol")
    sections = run(cwd, readelf, "-SW", image).stdout
    text_address, _ = section(sections, ".text")
    data_address, data_offset = section(sections, ".data")
    init_address, _ = section(sections, ".initcalls")
    require(text_address == final["__kernel_start"] == kernel_offset + 0x01000000,
            "kernel text is not at the scripted high-half address")
    require(symbol_table["__text_start"] == (text_address, symbol_table["boot_entry"][1]),
            "script-defined text symbol lost its section")
    require(symbol_table["phys_boot_entry"][1] == "ABS", "physical entry is not absolute")
    require(init_address == (text_address + 0x10000), "MAXPAGESIZE did not follow -z max-page-size")
    require(init_address == final["__initcalls_start"] == final["init_first"]
            and final["init_second"] == init_address + 1
            and final["__initcalls_end"] == init_address + 2,
            "initcall order did not follow the built-in archive")
    segments = run(cwd, readelf, "-lW", image).stdout
    loads = [line.split() for line in segments.splitlines() if line.strip().startswith("LOAD ")]
    require(len(loads) == 2 and all(int(load[2], 16) - int(load[3], 16) == kernel_offset
                                    for load in loads), segments)
    require(all(int(load[-1], 16) == 0x10000 for load in loads), segments)

    contents = (cwd / image).read_bytes()
    pointer_offset = data_offset + final["kernel_pointer"] - data_address
    pointer = int.from_bytes(contents[pointer_offset:pointer_offset + 8], "little")
    require(pointer == final["kernel_marker"] + 3, "final link lost the pointer relocation or addend")
    final_relocs = run(cwd, readelf, "-rW", image).stdout
    require("kernel_marker" in final_relocs, "--emit-relocs did not preserve the pointer relocation")
    notes = run(cwd, readelf, "-nW", image).stdout
    build_id = re.search(r"Build ID: ([0-9a-f]{40})\b", notes)
    require(build_id, notes)
    if native:
        _, note_offset = section(sections, ".notes")
        descriptor = note_offset + 16
        require(contents[descriptor:descriptor + 20].hex() == build_id[1], notes)
        cleared = contents[:descriptor] + bytes(20) + contents[descriptor + 20:]
        require(hashlib.sha1(cleared).hexdigest() == build_id[1], "incorrect native build ID")


def verify(cwd, cc, command):
    ar = compiler_tool(cwd, cc, "ar") or shutil.which("llvm-ar")
    readelf = compiler_tool(cwd, cc, "readelf") or shutil.which("llvm-readelf")
    if not ar or not readelf:
        print("SKIP: ar and readelf are needed for the kernel link fixture")
        return 77
    compile_sources(cwd, cc)
    header = (cwd / "boot entry.o").read_bytes()[:20]
    if header[4:6] != b"\x02\x01" or header[18:20] != b"\x3e\x00":
        print("SKIP: the kernel plugin and this fixture require AMD64 ELF objects")
        return 77
    linker = find_gnu_ld(cwd, cc)

    built_in, early_lib, late_lib = create_archives(cwd, ar)
    # Like Kbuild, include built-in members unconditionally and search the libraries as
    # a group. The early library must be rescanned to resolve the late library's call.
    grouped = ("--whole-archive", built_in, "--no-whole-archive",
               "--start-group", early_lib, late_lib, "--end-group")

    kernel_offset = 0xFFFFFFFF80000000
    script = "kernel image.lds"
    (cwd / script).write_text(SCRIPT.format(kernel_offset=kernel_offset), encoding="utf-8")
    flags = ("-T", script, "--build-id=sha1", "-z", "max-page-size=0x10000", "--emit-relocs")

    links = [(command, "native")]
    if linker is not None:
        links.append(((linker,), "reference"))
    for link, label in links:
        partial = f"{label} prelinked kernel.o"
        run(cwd, *link, "-r", "-o", partial, *grouped)
        verify_partial(cwd, readelf, partial)
        for stage, inputs in (("archive", grouped), ("prelinked", (partial,))):
            image = f"{label} {stage} kernel.elf"
            run(cwd, *link, *flags, "-o", image, *inputs)
            verify_image(cwd, readelf, image, kernel_offset, label == "native")

    # Without the early archive there is a real undefined reference at final link time.
    image = "native archive kernel.elf"
    existing = cwd / image
    contents = existing.read_bytes()
    failure = run(cwd, *command, *flags, "-o", image,
                  "boot entry.o", "init order.o", late_lib, check=False)
    require(failure.returncode != 0 and "kernel_tail" in failure.stderr,
            f"expected a diagnostic for kernel_tail\n{failure.stdout}{failure.stderr}")
    require(existing.is_file() and existing.read_bytes() == contents,
            "failed link changed the existing image")
    return 0


def main():
    if len(sys.argv) != 4:
        print(f"Usage: {sys.argv[0]} OBJCHAIN CC PLUGIN", file=sys.stderr)
        return 2
    objchain, cc, plugin = sys.argv[1:]
    compiler = Path(shutil.which(cc) or cc).resolve()
    with tempfile.TemporaryDirectory(prefix="objchain kernel link ") as directory:
        return verify(Path(directory), compiler,
                      (Path(objchain).resolve(), "kernel-ld", Path(plugin).resolve()))


if __name__ == "__main__":
    sys.exit(main())
