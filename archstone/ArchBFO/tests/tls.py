"""Verify TLS inspection through the CLI and the serialized descriptors."""

import pathlib
import shutil
import struct
import subprocess
import sys
import tempfile


CLI = pathlib.Path(sys.argv[1]).resolve()
CC = sys.argv[2]
FORMATS = pathlib.Path(__file__).resolve().parents[1] / "formats"


def command(*args, catalog=FORMATS, valid=True):
    result = subprocess.run([CLI, "--catalog", catalog, *args], text=True,
                            capture_output=True)
    if (result.returncode == 0) != valid:
        raise AssertionError((args, result.stdout, result.stderr))
    return result.stdout


def contains(text, *tokens):
    for token in tokens:
        assert token in text, (token, text)


def pe_image(bits):
    data = bytearray(0x600)
    coff = 0x84
    optional = coff + 20
    optional_size = 240 if bits == 64 else 224
    directory = optional + (112 if bits == 64 else 96)
    image_base = 0x140000000 if bits == 64 else 0x400000
    word = "Q" if bits == 64 else "I"
    width = bits // 8
    struct.pack_into("<H", data, 0, 0x5A4D)
    struct.pack_into("<II", data, 0x3c, 0x80, 0)
    struct.pack_into("<IHH", data, 0x80, 0x4550, 0x8664 if bits == 64 else 0x14c, 2)
    struct.pack_into("<H", data, coff + 16, optional_size)
    struct.pack_into("<H", data, optional, 0x20b if bits == 64 else 0x10b)
    struct.pack_into("<" + word, data, optional + (24 if bits == 64 else 28), image_base)
    struct.pack_into("<I", data, optional + 60, 0x200)
    struct.pack_into("<I", data, directory - 4, 16)
    struct.pack_into("<II", data, directory + 72, 0x1010, 4 * width + 8)
    sections = optional + optional_size
    struct.pack_into("<8sIIII", data, sections, b".rdata", 0x200, 0x1000, 0x200, 0x200)
    struct.pack_into("<8sIIII", data, sections + 40, b".tls", 0x200, 0x2000, 0x200, 0x400)
    struct.pack_into("<" + word * 4 + "II", data, 0x210,
                     image_base + 0x2000, image_base + 0x2004,
                     image_base + 0x1100, image_base + 0x21f0, 12, 0x400000)
    struct.pack_into("<" + word, data, 0x5f0, image_base + 0x3000)
    return data, directory + 72


def macho_image(bits, endian):
    word = "Q" if bits == 64 else "I"
    width = bits // 8
    header = 32 if bits == 64 else 28
    segment = 72 if bits == 64 else 56
    section = 80 if bits == 64 else 68
    commands = segment + 3 * section
    base = header + commands
    data = bytearray(base + 5 * width)
    struct.pack_into(endian + "6I", data, 0, 0xfeedfacf if bits == 64 else 0xfeedface,
                     0x1000007 if bits == 64 else 7, 3, 1, 1, commands)
    struct.pack_into(endian + "II16s" + word * 4 + "4I", data, header,
                     25 if bits == 64 else 1, commands, b"__DATA", 0, 5 * width,
                     base, 5 * width, 7, 3, 3, 0)
    for index, (name, kind, words, start) in enumerate((
        (b"__thread_vars", 19, 3, 0),
        (b"__thread_ptrs", 20, 1, 3),
        (b"__thread_init", 21, 1, 4),
    )):
        struct.pack_into(endian + "16s16s" + word * 2 + "5I", data,
                         header + segment + index * section, name, b"__DATA",
                         start * width, words * width, base + start * width, 2, 0, 0, kind)
    struct.pack_into(endian + word * 5, data, base, 0x1234, 2, 8, 0x5678, 0x9abc)
    return data, header + segment + 32 + width


with tempfile.TemporaryDirectory(prefix="archbfo-tls-") as directory:
    temp = pathlib.Path(directory)
    binary_catalog = temp / "bfoir"
    binary_catalog.mkdir()

    def inspect(fmt, data):
        image = temp / fmt
        image.write_bytes(data)
        source = command("inspect", image, "--format", fmt)
        command("compile", FORMATS / (fmt + ".abfo"),
                "-o", binary_catalog / (fmt + ".bfoir"))
        assert command("inspect", image, "--format", fmt, catalog=binary_catalog) == source
        return source

    for bits in (32, 64):
        fmt = f"pe{bits}"
        data, slot = pe_image(bits)
        text = inspect(fmt, data)
        contains(text, "tls_directory[0]", "template_size=0x4", "zero_fill=0xc",
                 "alignment_code=0x4", "tls_callbacks[0]", "tls_template=0x1")
        image = temp / fmt
        invalid = bytearray(data)
        struct.pack_into("<I", invalid, slot, 0xf000)
        image.write_bytes(invalid)
        command("verify", image, "--format", fmt, valid=False)
        invalid = bytearray(data)
        invalid[0x5f0:] = b"\xff" * 16
        image.write_bytes(invalid)
        command("verify", image, "--format", fmt, valid=False)

        for endian, suffix in (("<", "le"), (">", "be")):
            fmt = f"macho{bits}{suffix}"
            data, size_field = macho_image(bits, endian)
            text = inspect(fmt, data)
            contains(text, "tlv_descriptors[0]", "thunk=0x1234", "key=0x2",
                     "template_offset=0x8", "tls_kind=0x3", "tls_kind=0x4",
                     "tls_kind=0x5", "value=0x5678", "value=0x9abc")
            data[size_field] ^= 1
            image = temp / fmt
            image.write_bytes(data)
            command("verify", image, "--format", fmt, valid=False)

    asm = temp / "tls.s"
    asm.write_text("""
.text
.globl read_tls
read_tls:
    leaq tls_var@TLSDESC(%rip), %rax
    call *tls_var@TLSCALL(%rax)
    movq external_tls@GOTTPOFF(%rip), %rcx
    ret
.section .tdata,"awT",@progbits
.globl tls_var
.type tls_var,@tls_object
tls_var: .long 42
.section .tbss,"awT",@nobits
.balign 8
.zero 8
.section .note.GNU-stack,"",@progbits
""")
    obj = temp / "tls.o"
    linked = temp / "tls.so"
    subprocess.run([CC, "-c", asm, "-o", obj], check=True)
    subprocess.run([CC, "-shared", "-nostdlib", obj, "-o", linked], check=True)
    with asm.open("a") as source:
        source.write("""
.text
    .byte 0x66
    leaq tls_var@TLSGD(%rip), %rdi
    .byte 0x66, 0x66, 0x48
    call __tls_get_addr@PLT
    leaq tls_var@TLSLD(%rip), %rdi
    call __tls_get_addr@PLT
    movl %fs:tls_var@TPOFF, %eax
""")
    subprocess.run([CC, "-c", asm, "-o", obj], check=True)
    text = inspect("elf64le", obj.read_bytes())
    contains(text, "name=.tdata", "name=.tbss", "name=tls_var", "tls=0x1",
             "tls_reloc=0x1", "tls_reloc=0x2", "tls_reloc=0x3", "tls_reloc=0x4",
             "tls_reloc=0x5", "tls_reloc=0x6")
    text = inspect("elf64le", linked.read_bytes())
    contains(text, "tls_zero_fill=0xc", "tls_reloc=0x7", "tag=0x1e", "value=0x10")
    oracle = subprocess.run(["readelf", "-lWr", linked], check=True, text=True,
                            capture_output=True).stdout
    contains(oracle, "TLS", "R_X86_64_TLSDESC")
    image = bytearray(linked.read_bytes())
    phoff = struct.unpack_from("<Q", image, 32)[0]
    stride, count = struct.unpack_from("<HH", image, 54)
    tls = next(row for row in range(phoff, phoff + count * stride, stride)
               if struct.unpack_from("<I", image, row)[0] == 7)
    struct.pack_into("<Q", image, 40, 0)
    struct.pack_into("<HH", image, 60, 0, 0)
    linked.write_bytes(image)
    contains(command("inspect", linked), "tls_zero_fill=0xc", "tls_dynamic[0]")
    struct.pack_into("<Q", image, tls + 40, 0)
    linked.write_bytes(image)
    command("verify", linked, valid=False)

    if shutil.which("clang"):
        source = temp / "tls.c"
        source.write_text("_Thread_local int value = 42; int read_tls(void) { return value; }\n")
        for target, flags, fmt, expected in (
            ("aarch64-linux-gnu", ["-fPIC"], "elf64le", ("tls_reloc=0x5", "tls_reloc=0x6")),
            ("arm64-apple-macos11", [], "macho64le", ("tlv_reference=0x1", "tlv_descriptors[0]")),
            ("x86_64-pc-windows-msvc", [], "coff64", ("tls_template=0x1", "section_relative=0x1")),
        ):
            result = subprocess.run(["clang", "-target", target, *flags, "-c", source, "-o", obj],
                                    text=True, capture_output=True)
            if result.returncode == 0:
                contains(inspect(fmt, obj.read_bytes()), *expected)
            else:
                print(f"Skipping TLS cross-object check: clang target {target} unavailable")

print("ELF, Mach-O and PE/COFF TLS checks passed")
