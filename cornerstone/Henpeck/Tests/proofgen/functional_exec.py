#!/usr/bin/env python3
"""Run the same extracted IR fixture with independent executable target toolchains.

Each PG_* override is an executable path (a wrapper script is allowed).
Absent toolchains are explicit skips; --require-all makes skips failures.
"""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

EXPECTED = "53 -123456789312345678901234567890 12 true"


def tool(env, default):
    return shutil.which(os.environ.get(env, default))


def run(args, cwd):
    result = subprocess.run(args, cwd=cwd, text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, timeout=90, check=False)
    if result.returncode:
        raise RuntimeError(f"{args[0]} returned {result.returncode}:\n"
                           f"{result.stdout}\n{result.stderr}")
    return result.stdout.strip()


def append(path, text):
    with path.open("a", encoding="utf-8") as stream:
        stream.write("\n" + text + "\n")


def check(out, target):
    actual = out.replace("~", "-").replace("#t", "true").replace("True", "true")
    if actual != EXPECTED:
        raise AssertionError(f"{target}: {actual!r} != {EXPECTED!r}")
    print(f"{target}: executed and matched {EXPECTED}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fixture_builder", type=Path)
    parser.add_argument("--require-all", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="henpeck-functional-") as directory:
        root = Path(directory)
        run([str(args.fixture_builder.resolve()), str(root)], root)
        misses = []
        ocaml = tool("PG_OCAMLC", "ocamlc")
        if ocaml:
            append(root / "proofgen.ml", r'''
let () =
  let (n,(z,(w,b))) = proofgen_entry (Z.of_int 5) in
  Printf.printf "%s %s %s %b\n" (Z.to_string n) (Z.to_string z) (Z.to_string w) b
''')
            run([ocaml, "-I", "+zarith", "zarith.cma", "proofgen.ml",
                 "-o", "proofgen.byte"], root)
            interpreter = tool("PG_OCAMLRUN", "ocamlrun")
            check(run([interpreter, "proofgen.byte"] if interpreter
                      else [str(root / "proofgen.byte")], root), "OCaml")
        else:
            misses.append("OCaml+Zarith")
        sml = tool("PG_POLY", "poly")
        if sml:
            append(root / "proofgen.sml", r'''
val (n,(z,(w,b))) = proofgen_entry (5 : IntInf.int)
val _ = print (IntInf.toString n ^ " " ^ IntInf.toString z ^ " " ^ IntInf.toString w ^ " " ^ Bool.toString b ^ "\n")
''')
            check(run([sml, "--script", "proofgen.sml"], root), "Standard ML")
        else:
            misses.append("Poly/ML")
        scheme = tool("PG_GUILE", "guile")
        if scheme:
            path = root / "proofgen.scm"
            path.write_text("(import (scheme write))\n" + path.read_text(encoding="utf-8"),
                            encoding="utf-8")
            append(path, '''
(let ((r (proofgen_entry 5)))
  (write (car r)) (display " ") (write (car (cdr r))) (display " ")
  (write (car (cdr (cdr r)))) (display " ") (write (cdr (cdr (cdr r)))) (newline))
''')
            check(run([scheme, "--no-auto-compile", "--r7rs", "-s", "proofgen.scm"],
                      root), "Scheme")
        else:
            misses.append("Guile")
        ghc = tool("PG_GHC", "ghc")
        if ghc:
            (root / "Main.hs").write_text('''module Main where
import ProofGen
main = let (n,(z,(w,b))) = proofgen_entry 5 in
  putStrLn (unwords [show n,show z,show w,show b])
''', encoding="utf-8")
            run([ghc, "Main.hs", "ProofGen.hs", "-o", "main"], root)
            check(run([str(root / "main")], root), "Haskell")
        else:
            misses.append("GHC")
        for missing in misses:
            print(f"SKIP {missing}: executable not found")
        if misses and args.require_all:
            raise SystemExit(1)


if __name__ == "__main__":
    main()
