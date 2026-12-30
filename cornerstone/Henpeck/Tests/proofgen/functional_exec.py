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

EXPECTED = ("53", "-123456789312345678901234567890", "12", "true", "0")
# Probes use throwing host callbacks to make eager evaluation observable.
STRICT_RESULTS = "11 13 14 ok 16 17 18 20 ok 22".split()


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


def check(out, target, cases):
    results = out.splitlines()
    if len(results) != len(cases):
        raise AssertionError(f"{target}: expected {len(cases)} results, got {len(results)}\n{out}")
    for (inputs, expected), line in zip(cases, results):
        actual = tuple(line.replace("~", "-").replace("#t", "true").replace("True", "true").split())
        if actual != expected:
            raise AssertionError(f"{target}: {inputs}: {actual!r} != {expected!r}")
    print(f"{target}: {len(cases)} results matched the IR evaluator")


def oracle(inputs):
    """Independent arithmetic model for the same cases, without the IR evaluator."""
    n, z, w, k, mode, a, b, c = map(int, inputs)
    m = n + 1
    natural = 20 + 3*m + m*(m-1)//2 + max(0, m-20) + a + 2*b + 3*c
    word = [w+k, w-k, w*k, w << k if k < 64 else 0,
            w >> k if k < 64 else 0, w & k, w | k, w ^ k, -w][mode]
    return (str(natural), str(-z - 300000000000000000000), "12", "true",
            str(word & ((1 << 64) - 1)))


def check_strict(out, target):
    if out.splitlines() != STRICT_RESULTS:
        raise AssertionError(f"{target}: unexpected evaluation order: {out!r}")
    print(f"{target}: {len(STRICT_RESULTS)} evaluation-order probes matched")


def run_ocaml(ocaml, root):
    run([ocaml, "-I", "+zarith", "zarith.cma", "program.ml", "driver.ml",
         "-o", "proofgen.byte"], root)
    interpreter = tool("PG_OCAMLRUN", "ocamlrun")
    return run([interpreter, "proofgen.byte"] if interpreter
               else [str(root / "proofgen.byte")], root)


def scheme_driver(root, body):
    path = root / "driver.scm"
    module = (root / "program.scm").read_text(encoding="utf-8")
    path.write_text("(import (scheme write))\n" + module + body, encoding="utf-8")
    return path


def run_scheme(scheme, root):
    return run([scheme, "--no-auto-compile", "--r7rs", "-s", "driver.scm"], root)


def run_haskell(ghc, root):
    run([ghc, "-O0", "Main.hs", "Program.hs", "-o", "main"], root)
    return run([str(root / "main")], root)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fixture_builder", type=Path)
    parser.add_argument("--require-all", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="henpeck-functional-") as directory:
        root = Path(directory)
        strict = root / "strict"
        run([str(args.fixture_builder.resolve()), str(root)], root)
        cases = []
        for line in (root / "cases.txt").read_text(encoding="utf-8").splitlines():
            fields = line.split()
            inputs, expected = fields[:8], tuple(fields[8:])
            if expected != oracle(inputs):
                raise AssertionError(f"IR evaluator disagreed with the arithmetic model: {line}")
            cases.append((inputs, expected))
        if not cases or cases[0][1] != EXPECTED:
            raise AssertionError("incorrect fixed fixture")
        misses = []
        ocaml = tool("PG_OCAMLC", "ocamlc")
        if ocaml:
            driver = root / "driver.ml"
            append(driver, r'''
open Program
let test n z w k mode a b c =
  let zi = Z.of_string in
  let tree = PGC_1_1 (zi a, PGC_1_0 (zi b), PGC_1_0 (zi c)) in
  let PGC_2_0 (n,z,w,b,v) = proofgen_entry (zi n) (zi z) (zi w) (zi k) (zi mode) tree in
  Printf.printf "%s %s %s %b %s\n" (Z.to_string n) (Z.to_string z)
                (Z.to_string w) b (Z.to_string v)
''')
            for inputs, _ in cases:
                append(driver, "let () = test " + " ".join(f'"{x}"' for x in inputs))
            check(run_ocaml(ocaml, root), "OCaml", cases)
            append(strict / "driver.ml", '''
let test i =
  let probe n = failwith (Z.to_string n) in
  print_endline (try if Program.proofgen_entry (Z.of_int i) probe then "ok" else "false"
                 with Failure label -> label)
let () = for i = 0 to 9 do test i done
''')
            check_strict(run_ocaml(ocaml, strict), "OCaml")
        else:
            misses.append("OCaml+Zarith")
        sml = tool("PG_POLY", "poly")
        if sml:
            driver = root / "driver.sml"
            append(driver, r'''
use "program.sml";
fun test n z w k mode a b c =
  let val tree = PGC_1_1 (a, PGC_1_0 b, PGC_1_0 c)
      val PGC_2_0 (n,z,w,b,v) = proofgen_entry n z w k mode tree
      val si = IntInf.toString
  in print (si n ^ " " ^ si z ^ " " ^ si w ^ " " ^ Bool.toString b ^ " " ^ si v ^ "\n") end;
''')
            for inputs, _ in cases:
                append(driver, "val _ = test " + " ".join(x.replace("-", "~") for x in inputs))
            check(run([sml, "--script", "driver.sml"], root), "Standard ML", cases)
            append(strict / "driver.sml", r'''
use "program.sml";
exception Mark of IntInf.int;
fun probe n = raise Mark n;
fun test i = print ((if proofgen_entry i probe then "ok" else "false")
                    handle Mark n => IntInf.toString n);
val _ = List.app (fn i => (test (IntInf.fromInt i); print "\n")) (List.tabulate (10, fn i => i));
''')
            check_strict(run([sml, "--script", "driver.sml"], strict), "Standard ML")
        else:
            misses.append("Poly/ML")
        scheme = tool("PG_GUILE", "guile")
        if scheme:
            path = scheme_driver(root, '''
(define (test n z w k mode a b c)
  (let* ((tree (vector 3 a (vector 2 b) (vector 2 c)))
         (r (proofgen_entry n z w k mode tree)))
    (unless (= 4 (vector-ref r 0)) (error "bad result tag"))
    (write (vector-ref r 1))
    (for-each (lambda (i) (display " ") (write (vector-ref r i))) '(2 3 4 5))
    (newline)))
''')
            for inputs, _ in cases:
                append(path, "(test " + " ".join(inputs) + ")")
            check(run_scheme(scheme, root), "Scheme", cases)
            scheme_driver(strict, '''
(define (test i)
  (guard (marker (else (write marker)))
    (display (if (proofgen_entry i raise) "ok" "false")))
  (newline))
(for-each test '(0 1 2 3 4 5 6 7 8 9))
''')
            check_strict(run_scheme(scheme, strict), "Scheme")
        else:
            misses.append("Guile")
        ghc = tool("PG_GHC", "ghc")
        if ghc:
            path = root / "Main.hs"
            append(path, '''module Main where
import ProofGen
test n z w k mode a b c =
  let tree = PGC_1_1 a (PGC_1_0 b) (PGC_1_0 c)
      PGC_2_0 n' z' w' b' v = proofgen_entry n z w k mode tree
  in putStrLn (unwords [show n',show z',show w',show b',show v])
main = do
''')
            for inputs, _ in cases:
                append(path, "  test " + " ".join(f"({x})" for x in inputs))
            check(run_haskell(ghc, root), "Haskell", cases)
            append(strict / "Main.hs", '''
module Main where
import Control.Exception (ErrorCall, displayException, evaluate, try)
import ProofGen
test i = do
  result <- try (evaluate (proofgen_entry i (error . show))) :: IO (Either ErrorCall Bool)
  putStrLn $ case result of
    Left marker -> takeWhile (/= '\\n') (displayException marker)
    Right b -> if b then "ok" else "false"
main = mapM_ test [0..9]
''')
            check_strict(run_haskell(ghc, strict), "Haskell")
        else:
            misses.append("GHC")
        for missing in misses:
            print(f"SKIP {missing}: executable not found")
        if misses and args.require_all:
            raise SystemExit(1)


if __name__ == "__main__":
    main()
