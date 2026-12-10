"""Generate Millstone profile sources and a Cephyr CCAMR extension."""
import argparse
import re
import subprocess
import sys
import tomllib
from pathlib import Path

import yaml


HERE = Path(__file__).resolve().parent
MILLSTONE = HERE.parents[3] / "millstone"
HOST_KERNELS = {"termutils", "pty", "process-stream", "socket"}


def resolve(roots, catalog):
    ordered = {}
    paths = {}

    def visit(name, ancestors):
        chain = (*ancestors, name)
        if name in ancestors or name in ordered:
            return
        if name not in catalog:
            raise ValueError("unknown kernel: " + " -> ".join(chain))
        for dep in catalog[name]["dependencies"]:
            visit(dep, chain)
        ordered[name] = catalog[name]
        paths[name] = chain

    for name in roots:
        visit(name, ())
    return ordered, paths


def generate(config, profile, out):
    if not re.fullmatch(r"[a-zA-Z_][a-zA-Z0-9_]*", profile):
        raise ValueError("profile name must be a C identifier")
    roots = tomllib.loads(config.read_text())["profiles"][profile]["kernels"]
    if not isinstance(roots, list) or not all(isinstance(s, str) for s in roots):
        raise ValueError("kernels must be an array of names")
    with (MILLSTONE / "MANIFEST.yaml").open() as manifest:
        catalog = {m["name"]: m for m in yaml.safe_load(manifest)["modules"]}
    modules, paths = resolve(roots, catalog)
    headers = [Path(m["header"]).relative_to("kernels") for m in modules.values()]
    macros = dict.fromkeys(m["macro"] for m in modules.values() if m.get("macro"))
    guard = f"MILLSTONE_PROFILE_{profile}_H"
    header = [f"#ifndef {guard}", f"#define {guard}"]
    header.extend(f'#include "{h}"' for h in headers)
    source = [f"#define {macro}" for macro in macros]
    source.append(f'#include "{profile}.h"')
    extension = (HERE / "profile.ccamr.in").read_text()
    entries = "\n".join(f'    ["{name}"] = true,' for name in modules)
    host = ", ".join(sorted(HOST_KERNELS.intersection(modules)))
    extension = extension.replace("@PROFILE@", profile).replace("@ENTRIES@", entries)
    out.mkdir(parents=True, exist_ok=True)
    (out / f"{profile}.ccamr").write_text(extension.replace("@HOST@", host))
    (out / f"{profile}.h").write_text("\n".join([*header, "#endif", ""]))
    (out / f"{profile}_impl.c").write_text("\n".join(source) + "\n")
    return paths


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile")
    parser.add_argument("--config", type=Path, default=Path("Millstone.toml"))
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--explain", action="store_true")
    parser.add_argument("--check", action="store_true", help="compile, link and execute a native probe")
    parser.add_argument("--cc", default="cephyr")
    parser.add_argument("--cflag", action="append", default=[])
    args = parser.parse_args()
    paths = generate(args.config, args.profile, args.out)
    if args.explain:
        for path in paths.values():
            print(" -> ".join(path))
    if args.check:
        import tempfile
        with tempfile.TemporaryDirectory() as work:
            folder = Path(work)
            common = [args.cc, *args.cflag, "-I", str(MILLSTONE / "kernels"), "-I", str(args.out)]
            if Path(args.cc).name == "cephyr":
                common += ["-CX", str((args.out / f"{args.profile}.ccamr").resolve())]
            include = f'#include "{args.profile}.h"\n'
            consumer = folder / "consumer.c"
            consumer.write_text(include + ("#pragma cephyr millstone_require termkey\n" +
                (HERE / "termkey_probe.c.in").read_text() if "termkey" in paths else
                "int probe(void) { return 0; }\n"))
            main_file = folder / "main.c"
            main_file.write_text(include + "int probe(void);\nint main(void) { return probe(); }\n")
            objects = []
            for index, src in enumerate([args.out / f"{args.profile}_impl.c", consumer, main_file]):
                obj = folder / f"{index}.o"
                subprocess.run([*common, "-c", src, "-o", obj], check=True)
                objects.append(obj)
            exe = folder / "probe"
            subprocess.run([args.cc, *args.cflag, *objects, "-o", exe], check=True)
            subprocess.run([exe], check=True)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError, yaml.YAMLError) as error:
        sys.exit(str(error))
