"""Canonical backend-generation command registrations."""
import argparse
import json
from pathlib import Path
import re
import sys
from archml.api import ArchMLError, compile_file, load_database
from archml import api as ml
from .core import Engine

_IRGEN_ASSEMBLERS = ("gas", "nasm", "fasm", "llvm", "sandstone", "archml", "archasm")
_IRGEN_LINKERS = ("gnu", "gold", "mold", "lld", "objchain")
_IRGEN_TOOL_OPTIONS = (
    "assembler", "assembler_program", "assembler_format", "llvm_triple", "llvm_mattr",
    "sandstone_bank", "sandstone_archml", "sandstone_syntax", "archasm_syntax",
    "linker", "linker_program", "linker_script", "lto", "lto_driver",
)
_IRGEN_TOOL_INPUTS = ("linker_script", "sandstone_bank", "sandstone_archml")
_IRGEN_TOOL_PROGRAMS = ("assembler_program", "linker_program", "lto_driver")


def _generation_option(text):
    name, sep, value = text.partition("=")
    if not sep or not re.fullmatch(r"[A-Za-z][A-Za-z0-9_.-]*", name):
        raise argparse.ArgumentTypeError("expected OPTION=JSON")
    try:
        parsed = json.loads(value)
    except json.JSONDecodeError as exc:
        raise argparse.ArgumentTypeError(
            f"invalid JSON value for generation option {name!r}: {exc.msg}"
        ) from None
    return name, parsed


def _ir_generate(args):
    paths = [*args.databases, *args.database]
    inputs = paths or ml.standard_spec_entry_points()

    options = {}
    for name, value in args.option:
        if name in options:
            raise ArchMLError(f"duplicate generation option {name!r}")
        options[name] = value
    if args.no_oracle:
        if "oracle" in options:
            raise ArchMLError(
                "oracle was specified by both --no-oracle and --option"
            )
        options["oracle"] = False
    if args.target is not None:
        if "target" in options:
            raise ArchMLError(
                "target was specified by both --target and --option"
            )
        options["target"] = args.target
    for name in ("profile", "abi", *_IRGEN_TOOL_OPTIONS):
        value = getattr(args, name)
        if value is not None:
            if name in options:
                flag = "no-lto" if name == "lto" and not value else name.replace("_", "-")
                raise ArchMLError(f"{name} was specified by both --{flag} and --option")
            options[name] = value
    # --force must not replace a configured script, bank, or executable
    # supplied by path under the destination.
    inputs = [*inputs]
    for name in (*_IRGEN_TOOL_INPUTS, *_IRGEN_TOOL_PROGRAMS):
        value = options.get(name)
        if (isinstance(value, str) and value and "\0" not in value
                and (name in _IRGEN_TOOL_INPUTS or "/" in value or "\\" in value)):
            inputs.append(value)
    engine = Engine()
    session = engine.session(paths or ml.standard_spec_entry_points(), representation=args.ir, options={**options, "pipeline": True})
    engine.write("IRGen", session, args.output, input_paths=inputs, force=args.force)


def _target_ir_lift(args):
    from .irgen.target_ir import TargetIR
    target=TargetIR(ml.load_database(args.database))
    source=Path(args.input)
    if source.stat().st_size>16*1024*1024:raise ArchMLError("target IR input exceeds 16 MiB")
    program=target.from_assembly(source.read_text(encoding="utf-8")) if args.format=="assembly" else target.lift(source.read_bytes())
    if Path(args.output).resolve() in {source.resolve(),Path(args.database).resolve()}:
        raise ArchMLError("target IR output would overwrite input")
    Path(args.output).write_text(json.dumps(program,indent=2,sort_keys=True)+"\n",encoding="utf-8")


def _target_ir_emit(args):
    from .irgen.target_ir import TargetIR
    target=TargetIR(ml.load_database(args.database))
    source=Path(args.input);dest=Path(args.output)
    if source.stat().st_size>64*1024*1024:raise ArchMLError("target IR JSON exceeds 64 MiB")
    try:
        program=json.loads(source.read_text(encoding="utf-8"), object_pairs_hook=ml.json_object,parse_constant=ml.reject_json_constant)
    except (ValueError,RecursionError) as exc:
        raise ArchMLError(f"invalid target IR JSON: {exc}") from exc
    if dest.resolve() in {source.resolve(),Path(args.database).resolve()}:
        raise ArchMLError("target IR output would overwrite input")
    if args.format=="binary":dest.write_bytes(target.encode(program))
    else:dest.write_text(target.render(program),encoding="utf-8")


def _native_object(args):
    from .irgen.objectwriter import assemble_object

    assemble_object(args.backend, args.assembler, args.assembler_flavor,
                    args.source, args.output, target=args.target)


def _native_assemble(args):
    from .irgen.objectwriter import assemble_gas
    assemble_gas(args.assembler, args.source, args.output, target=args.target)


def _native_link(args):
    from .irgen.objectwriter import link_executable

    link_executable(args.linker, args.objects, args.entry, args.output,
                    target=args.target, flavor=args.linker_flavor, formats=args.formats)


def register_legacy_commands(commands):
    irgen = commands.add_parser(
        "irgen",
        help="generate a standalone C99 IR implementation and pipeline support",
    )
    irgen.add_argument(
        "ir",
        help=(
            "IR representation: gated, memory-ssa, sea-of-nodes, anf, cps, "
            "typed-tac, untyped-tac, or supercombinators"
        ),
    )
    irgen.add_argument(
        "databases",
        nargs="*",
        metavar="ARCHDB",
        help="compiled ArchDB(s); omit to compile every bundled stdspec entry point",
    )
    irgen.add_argument(
        "-d",
        "--database",
        "--archdb",
        action="append",
        default=[],
        metavar="ARCHDB",
        help="add a compiled ArchDB (repeatable; may be combined with positional inputs)",
    )
    irgen.add_argument(
        "-o",
        "--output",
        required=True,
        metavar="DIRECTORY",
        help="atomic output directory",
    )
    irgen.add_argument(
        "--option",
        action="append",
        type=_generation_option,
        default=[],
        metavar="NAME=JSON",
        help="pass a JSON-compatible generation option (repeatable)",
    )
    irgen.add_argument(
        "--target",
        metavar="ARCHITECTURE",
        help=(
            "choose the final pipeline/emitter target when generating for "
            "multiple ArchDBs (all selected targets remain in shared facts)"
        ),
    )
    irgen.add_argument(
        "--no-oracle",
        action="store_true",
        help="omit the generated Oracle IPC and annotation support",
    )
    irgen.add_argument(
        "--profile", choices=("legacy", "native"),
        help="include the native runtime backend for a supported compiled target",
    )
    irgen.add_argument(
        "--abi", metavar="ABI",
        help="native backend ABI name (LP64, SysVAMD64, or AAPCS64, depending on target)",
    )
    irgen.add_argument(
        "--assembler", choices=_IRGEN_ASSEMBLERS,
        help="provider for generated Assembler.sh (default: gas; llvm uses llvm-mc)",
    )
    irgen.add_argument(
        "--assembler-program", metavar="PROGRAM",
        help="override the selected external assembler executable",
    )
    irgen.add_argument(
        "--assembler-format", metavar="FORMAT",
        help="select a provider-specific output format",
    )
    irgen.add_argument(
        "--llvm-triple", metavar="TRIPLE",
        help="select an explicit target triple for llvm-mc",
    )
    irgen.add_argument(
        "--llvm-mattr", metavar="FEATURES",
        help="set comma-separated llvm-mc attributes such as +m",
    )
    irgen.add_argument(
        "--sandstone-bank", metavar="PATH",
        help="SymAS bank for the Sandstone assembler",
    )
    irgen.add_argument(
        "--sandstone-archml", metavar="PATH",
        help="optional Sandstone ArchML profile (may replace a SymAS bank)",
    )
    irgen.add_argument(
        "--sandstone-syntax", metavar="NAME",
        help="syntax from the selected SymAS bank",
    )
    irgen.add_argument(
        "--archasm-syntax", metavar="NAME",
        help="named ArchASM syntax profile",
    )
    irgen.add_argument(
        "--linker", choices=_IRGEN_LINKERS,
        help="provider for generated Linker.sh (default: gnu)",
    )
    irgen.add_argument(
        "--linker-program", metavar="PROGRAM",
        help="override the selected linker executable",
    )
    irgen.add_argument(
        "--linker-script", metavar="PATH",
        help="layout script for an ld-compatible provider (Lua is unsupported)",
    )
    irgen.add_argument(
        "--lto-driver", metavar="PROGRAM",
        help="GCC driver for GNU ld, Gold or Mold LTO",
    )
    lto = irgen.add_mutually_exclusive_group()
    lto.add_argument(
        "--lto", dest="lto", action="store_true", default=None,
        help="enable link-time optimization in Linker.sh",
    )
    lto.add_argument(
        "--no-lto", dest="lto", action="store_false",
        help="disable link-time optimization (the default)",
    )
    irgen.add_argument(
        "--force",
        action="store_true",
        help="replace a nonempty output directory (input paths remain protected)",
    )
    irgen.set_defaults(handler=_ir_generate)
    lift=commands.add_parser("ir-lift",help="Lift raw instruction bytes or legacy assembly to target IR JSON")
    lift.add_argument("database");lift.add_argument("input")
    lift.add_argument("-o","--output",required=True)
    lift.add_argument("--format",choices=("binary","assembly"),default="binary")
    lift.set_defaults(handler=_target_ir_lift)
    emit=commands.add_parser("ir-emit",help="Encode or render validated target IR JSON records")
    emit.add_argument("database");emit.add_argument("input")
    emit.add_argument("-o","--output",required=True)
    emit.add_argument("--format",choices=("binary","text"),default="binary")
    emit.set_defaults(handler=_target_ir_emit)


    native_obj = commands.add_parser(
        "native-object", help="compile runtime MachineIR through a selected native ELF assembler",
    )
    native_obj.add_argument("source", help="runtime MachineIR text path (or '-' for stdin)")
    native_obj.add_argument("--backend", required=True, help="generated archml-backend executable")
    native_obj.add_argument("--assembler", required=True, help="configured ArchASM or legacy external assembler")
    native_obj.add_argument("--assembler-flavor", choices=("clang", "gnu", "archasm"), default="clang")
    native_obj.add_argument("--target", choices=("AMD64", "AArch64", "RISCV64IM", "RISCV64"), default="RISCV64IM")
    native_obj.add_argument("-o", "--output", required=True, help="destination ELF object file")
    native_obj.set_defaults(handler=_native_object)

    gas = commands.add_parser("native-assemble", help="assemble ArchBE SDK GAS output using ArchASM")
    gas.add_argument("source", help="emitted assembly path")
    gas.add_argument("--assembler", required=True, help="ArchASM executable")
    gas.add_argument("--target", choices=("AMD64", "AArch64", "RISCV64IM", "RISCV64"), required=True)
    gas.add_argument("-o", "--output", required=True, help="destination ELF object file")
    gas.set_defaults(handler=_native_assemble)

    native_link = commands.add_parser(
        "native-link", help="link reviewed ELF objects into a static executable",
    )
    native_link.add_argument("objects", nargs="+", help="relocatable ELF objects")
    native_link.add_argument("--linker", required=True, help="configured ArchLLD or ld.lld executable")
    native_link.add_argument("--linker-flavor", choices=("lld", "archlld"), default="lld")
    native_link.add_argument("--target", choices=("AMD64", "AArch64", "RISCV64IM", "RISCV64"), default="RISCV64IM")
    native_link.add_argument("--formats", help="ArchBFO format descriptor directory for ArchLLD")
    native_link.add_argument("--entry", default="_start", help="entry symbol (default: _start)")
    native_link.add_argument("-o", "--output", required=True, help="destination ELF executable")
    native_link.set_defaults(handler=_native_link)



def main(argv=None):
    parser=argparse.ArgumentParser(prog="archbe")
    register_legacy_commands(parser.add_subparsers(dest="command", required=True))
    args=parser.parse_args(argv)
    try:
        args.handler(args)
    except (ArchMLError, OSError, UnicodeError) as exc:
        print(f"archbe: error: {exc}", file=sys.stderr)
        return 1
    return 0
