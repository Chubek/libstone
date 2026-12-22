#!/usr/bin/env python3
"""Install a built tree into an isolated prefix and test its public package."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile


def run(*args, **kwargs):
    print("+", *map(str, args), flush=True)
    return subprocess.run(args, check=True, **kwargs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build_dir", type=Path, help="already-built CMake binary directory")
    parser.add_argument("--config", help="configuration for a multi-config generator")
    args = parser.parse_args()
    build = args.build_dir.resolve()
    if not (build / "CMakeCache.txt").is_file():
        parser.error("build_dir must contain CMakeCache.txt")
    consumer = Path(__file__).resolve().parent / "consumer"
    with tempfile.TemporaryDirectory(prefix="quoinstone-release-") as tmp:
        prefix = Path(tmp) / "prefix"
        consumer_build = Path(tmp) / "consumer-build"
        config = ["--config", args.config] if args.config else []
        run("cmake", "--install", str(build), "--prefix", str(prefix), *config)
        run("cmake", "-S", str(consumer), "-B", str(consumer_build),
            "-DCMAKE_PREFIX_PATH=" + str(prefix))
        run("cmake", "--build", str(consumer_build), *config)
        name = "consumer.exe" if os.name == "nt" else "consumer"
        exe = consumer_build / name
        if not exe.is_file() and args.config:
            exe = consumer_build / args.config / name
        run(str(exe))
        for name in ("quointex", "quoinlatex", "domtex", "domlatex", "quoinps"):
            tool = prefix / "bin" / (name + (".exe" if os.name == "nt" else ""))
            if not tool.is_file():
                raise RuntimeError(f"missing installed tool: {tool}")
        source = b"installed smoke test"
        for primary, alias in (("quointex", "domtex"), ("quoinlatex", "domlatex")):
            outputs = []
            for name in (primary, alias):
                tool = prefix / "bin" / (name + (".exe" if os.name == "nt" else ""))
                outputs.append(run(str(tool), "-f", "text", "-", input=source,
                                   stdout=subprocess.PIPE).stdout)
            if outputs[0] != outputs[1] or b"installed smoke test" not in outputs[0]:
                raise RuntimeError(f"{primary}/{alias} output mismatch")
    print("installed-package smoke passed")


if __name__ == "__main__":
    main()
