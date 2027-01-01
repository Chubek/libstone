"""ArchBE command line; the engine is explicitly selected or built locally."""
import argparse
import json
from pathlib import Path
import shutil
import sys

from . import __doc__ as description
from .irsynth import IRSynth, ProfileCollector, ExtensionPolicy, SelectorBank, synthesize_bank, verify_bank
from .irsynth.backend import canonical, target_model
from archml.api import load_database, ArchMLError
from .core import Engine
from .cli import _generation_option


def json_file(path):
    if Path(path).stat().st_size>1<<20:
        raise ArchMLError("JSON request exceeds 1 MiB")
    return json.loads(Path(path).read_text(encoding="utf-8"))


def engine_path(explicit):
    if explicit:
        return explicit
    candidate=Path(__file__).resolve().parents[1]/"build"/"besynth"
    if candidate.is_file():
        return candidate
    adjacent=Path(sys.argv[0]).resolve().with_name("besynth")
    if adjacent.is_file():return adjacent
    installed=shutil.which("besynth")
    if installed:
        return installed
    raise ArchMLError("build ArchBE with make, or pass --engine")


def main(argv=None, *, prog="archbe", allow_irgen=True):
    argv=list(sys.argv[1:] if argv is None else argv)
    if allow_irgen and argv and argv[0] in ("generate","irgen"):
        # Retain exactly the original ArchML CLI grammar and options.
        from .cli import main as backend_cli
        return backend_cli(["irgen",*argv[1:]])
    if allow_irgen and argv and argv[0] in ("ir-lift","ir-emit","native-object","native-assemble","native-link"):
        from .cli import main as backend_cli
        return backend_cli(argv)
    families = {g.name.casefold(): g.name for g in Engine().generators()} if allow_irgen else {}
    if argv and argv[0].casefold() in families and argv[0].casefold() != "irgen":
        argv = ["gen", families[argv[0].casefold()], *argv[1:]]
    parser=argparse.ArgumentParser(prog=prog, description=description,
        epilog="archbe generate ... uses the existing ArchML irgen command syntax." if allow_irgen else None)
    sub=parser.add_subparsers(dest="command",required=True)
    if allow_irgen:
        sub.add_parser("families", help="list ArchBE generator families")
        gen=sub.add_parser("gen", help="generate artifacts from .arch sources or ArchDBs")
        gen.add_argument("family", choices=tuple(families.values()))
        gen.add_argument("sources", nargs="*")
        gen.add_argument("--ir", default="typed-tac")
        gen.add_argument("--stdspec", action="store_true", help="load all bundled architectures")
        gen.add_argument("--option", action="append", type=_generation_option, default=[])
        gen.add_argument("-o", "--output", required=True, type=Path)
        gen.add_argument("--force", action="store_true")
    synth=sub.add_parser("synthesize")
    synth.add_argument("database",type=Path)
    synth.add_argument("query",type=Path)
    synth.add_argument("-o","--output",type=Path,required=True)
    synth.add_argument("--engine")
    synth.add_argument("--profile",type=Path)
    synth.add_argument("--extension-language",choices=tuple(ExtensionPolicy.LANGUAGES))
    synth.add_argument("--extension-library",type=Path)
    synth.add_argument("--extension-script",type=Path)
    verify=sub.add_parser("verify")
    verify.add_argument("database",type=Path);verify.add_argument("bundle",type=Path)
    verify.add_argument("--engine");verify.add_argument("--expected-request",type=Path)
    bank=sub.add_parser("synthesize-bank");bank.add_argument("database",type=Path);bank.add_argument("query",type=Path);bank.add_argument("-o","--output",type=Path,required=True);bank.add_argument("--engine");bank.add_argument("--profile",type=Path)
    bankverify=sub.add_parser("verify-bank");bankverify.add_argument("database",type=Path);bankverify.add_argument("bundle",type=Path);bankverify.add_argument("--engine")
    catalogue=sub.add_parser("inventory");catalogue.add_argument("database",type=Path);catalogue.add_argument("--literal-policy",choices=("native",))
    profile=sub.add_parser("profile")
    profile.add_argument("database",type=Path);profile.add_argument("measurements",type=Path)
    profile.add_argument("--literal-policy",choices=("native",));profile.add_argument("--hot-count",type=int,default=1);profile.add_argument("-o","--output",type=Path,required=True)
    args=parser.parse_args(argv)
    try:
        if args.command == "families":
            for family in Engine().generators():
                print(f"{family.name}: {family.description}")
            return 0
        if args.command == "gen":
            engine = Engine()
            options = dict(args.option)
            if len(options) != len(args.option):
                raise ArchMLError("duplicate generation option")
            if args.stdspec and args.sources:
                raise ArchMLError("choose explicit sources or --stdspec")
            kwargs = {"representation": args.ir, "options": options}
            session = engine.standard_session(**kwargs) if args.stdspec else engine.session(args.sources, **kwargs)
            engine.write(args.family, session, args.output, force=args.force)
            print(args.output)
            return 0
        db=load_database(args.database)
        if args.command=="inventory":
            _,w,pool,rows=target_model(db,literal_policy=args.literal_policy)
            print(json.dumps({"width":w,"scratch_registers":pool,"instructions":rows},indent=2))
        elif args.command=="profile":
            collector=ProfileCollector(db,args.hot_count,literal_policy=args.literal_policy)
            rows=json_file(args.measurements)
            if not isinstance(rows,list):raise ArchMLError("measurements must be a list")
            for row in rows:
                collector.observe(row["instruction"],row["count"],row["cycles"])
            with args.output.open("xb") as file:file.write(canonical(collector.snapshot())+b"\n")
        elif args.command=="synthesize-bank":
            sdk=IRSynth(engine_path(args.engine));result=synthesize_bank(sdk,db,json_file(args.query),profile=json_file(args.profile) if args.profile else None)
            verify_bank(sdk,db,result);result.write(args.output);print(args.output)
        elif args.command=="verify-bank":
            verify_bank(IRSynth(engine_path(args.engine)),db,SelectorBank.load(args.bundle));print("verified")
        elif args.command=="verify":
            sdk=IRSynth(engine_path(args.engine));bundle=sdk.load(args.bundle)
            sdk.verify(db,bundle,expected_request=json_file(args.expected_request) if args.expected_request else None)
            print("verified")
        else:
            query=json_file(args.query)
            if not isinstance(query,dict) or set(query)-{"inputs","goal","constants","height","rules","registers","operations","literal_policy"}:
                raise ArchMLError("unknown query field")
            ext=None
            if any((args.extension_language,args.extension_library,args.extension_script)):
                if not all((args.extension_language,args.extension_library,args.extension_script)):
                    raise ArchMLError("extension requires language, library and script")
                if args.extension_script.stat().st_size>65536:raise ArchMLError("script size limit")
                ext=ExtensionPolicy(args.extension_library,args.extension_language,
                                    args.extension_script.read_text(encoding="utf-8"))
            sdk=IRSynth(engine_path(args.engine))
            bundle=sdk.synthesize(db,**query,profile=json_file(args.profile) if args.profile else None,extension=ext)
            sdk.verify(db,bundle);bundle.write(args.output)
            print(args.output)
        return 0
    except (ArchMLError, KeyError, TypeError, ValueError, OSError) as exc:
        print(f"{prog}: {exc}",file=sys.stderr)
        return 1


if __name__=="__main__":
    raise SystemExit(main())
