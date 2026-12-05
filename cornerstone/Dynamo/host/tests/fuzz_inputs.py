#!/usr/bin/env python3
"""Deterministic, dependency-free input fuzzer for the Dynamo public surfaces.

What it fuzzes (all through the real entry points, no guessed verbs):

  ssa-json           dynamo verify --program FILE PROJECT       (SSA JSON reader)
  register-bytecode  dynamo verify --register-bytecode FILE ...  (DRVM v1 reader)
  stack-bytecode     dynamo verify --stack-bytecode FILE ...     (DSVM v1 reader)
  semantic-model     dynamo semantic FILE                        (semantic model JSON)
  sexp               compiled shim: dynamo::sem::sexp_to_expr    (C++-only entry)

The first four use `driver/dynamo` (the public CLI). The fifth exists only as a
C++ header entry point, so the harness compiles a tiny shim into its scratch
directory, exactly as a unit test would.

Mutation classes are split into two groups:

  must-refuse   the contract forbids the shape outright (empty input, truncation,
                trailing bytes, duplicate JSON keys, oversized integers, deep
                nesting, unknown operations, wrong arity, NUL bytes, invalid
                UTF-8, corrupt binary magic/version/count). ACCEPTING one of
                these is a finding.
  observational a single bit flip may still be a well-formed document, so an
                acceptance is reported in the summary but is not a finding.

Verdicts per case: refused (good), accepted (finding only for must-refuse),
crashed (always a finding: signal, sanitizer report, or exit >= 128), timed_out
(always a finding).

Findings are minimised by byte-level delta debugging, written to the corpus
directory named by the SHA-256 of the minimised payload, and recorded in
MANIFEST.jsonl. The exit status is non-zero only when there is a finding.

Determinism: one `random.Random(seed)` drives every case; the seed is printed
and accepted via `--seed`. No network access; the scratch directory is removed.

Usage:
  python3 host/tests/fuzz_inputs.py                       # defaults, 3 cases/class
  python3 host/tests/fuzz_inputs.py --seed 12345 --per-class 5
  python3 host/tests/fuzz_inputs.py --corpus /path/to/corpus --targets ssa-json sexp

Environment (or the matching flags):
  DYNAMO_HOST_BINARY      built dynamo-host      (driver --program/--bytecode)
  DYNAMO_SEMANTIC_BINARY  built dynamo-semantic  (`dynamo semantic`)
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import random
import re
import shutil
import struct
import subprocess
import sys
import tempfile

DEFAULT_SEED = 0xD1A4_F022_5EED_0001
HERE = Path(__file__).resolve().parent          # host/tests
DYNAMO_ROOT = HERE.parents[1]                   # cornerstone/Dynamo
DRIVER = DYNAMO_ROOT / "driver" / "dynamo"
EXAMPLES = DYNAMO_ROOT / "examples"

TIMEOUT = 15.0


# ---------------------------------------------------------------------------
# Result classification
# ---------------------------------------------------------------------------
class Result:
    ACCEPTED = "accepted"
    REFUSED = "refused"
    CRASHED = "crashed"
    TIMED_OUT = "timed_out"


SANITIZER_MARKERS = (
    "AddressSanitizer",
    "LeakSanitizer",
    "UndefinedBehaviorSanitizer",
    "runtime error:",
    "SEGV on unknown address",
    "stack-overflow",
)


def classify(returncode, stdout, stderr):
    """Map one completed process to (Result, detail)."""
    text = (stderr or "") + (stdout or "")
    if any(marker in text for marker in SANITIZER_MARKERS):
        return Result.CRASHED, "sanitizer report"
    if returncode < 0:
        return Result.CRASHED, "signal %d" % (-returncode)
    if returncode >= 128:
        return Result.CRASHED, "exit status %d" % returncode
    if returncode == 0:
        return Result.ACCEPTED, "exit 0"
    return Result.REFUSED, "exit %d: %s" % (returncode, first_error(stderr))


def first_error(stderr):
    for line in (stderr or "").splitlines():
        line = line.strip()
        if line:
            return line[:200]
    return "(no diagnostic)"


def run(command, cwd, timeout=TIMEOUT, env=None):
    try:
        proc = subprocess.run(command, cwd=str(cwd), capture_output=True,
                              text=True, errors="replace", timeout=timeout, env=env)
    except subprocess.TimeoutExpired:
        return Result.TIMED_OUT, "no result within %.0f s" % timeout
    except OSError as exc:
        return Result.CRASHED, "could not execute: %s" % exc
    return classify(proc.returncode, proc.stdout, proc.stderr)


# ---------------------------------------------------------------------------
# Tiny C++ shim for header-only entry points
# ---------------------------------------------------------------------------
SHIM_SOURCE = r"""
#include <dynamo/semantic.hpp>

#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    const std::string mode = argv[1];
    std::ifstream in(argv[2], std::ios::binary);
    if (!in) return 2;
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    try {
        if (mode == "sexp") {
            const auto e = dynamo::sem::sexp_to_expr(text);
            std::cout << dynamo::sem::expr_to_sexp(e) << "\n";
            return 0;
        }
        if (mode == "semantic-model") {
            const auto model = dynamo::sem::SemanticModel::from_json(text);
            std::cout << model.canonical_hash() << "\n";
            return 0;
        }
    } catch (const std::exception &e) {
        std::cerr << "refused: " << e.what() << "\n";
        return 3;                       // clean refusal, not a crash
    } catch (...) {
        std::cerr << "refused: unknown exception\n";
        return 3;
    }
    return 2;
}
"""


def build_shim(scratch, extra_flags=()):
    source = scratch / "parser_shim.cpp"
    source.write_text(SHIM_SOURCE, encoding="utf-8")
    binary = scratch / "parser_shim"
    compiler = os.environ.get("CXX", "c++")
    proc = subprocess.run(
        [compiler, "-std=c++20", "-O1", "-g", "-I",
         str(DYNAMO_ROOT / "host" / "include"), *extra_flags,
         str(source), "-o", str(binary)],
        capture_output=True, text=True, timeout=240)
    if proc.returncode != 0:
        raise RuntimeError("shim build failed:\n" + proc.stderr[-2000:])
    return binary


# ---------------------------------------------------------------------------
# Seeds
# ---------------------------------------------------------------------------
def encode_register(program):
    opcodes = {"const": 1, "add": 2, "sub": 3, "eq": 4, "jump": 5, "branch": 6,
               "ret": 7}
    instructions = program["instructions"]
    out = struct.pack("<4sHHIHH", b"DRVM", 1, 16, len(instructions), 24, 0)
    for inst in instructions:
        args = inst.get("args", [])
        targets = inst.get("targets", [])
        out += struct.pack("<BBHHHIIq", opcodes[inst["op"]], 0,
                           inst.get("dst", 0xFFFF),
                           *(args + [0xFFFF] * (2 - len(args))),
                           *(targets + [0xFFFFFFFF] * (2 - len(targets))),
                           inst.get("imm", 0))
    return out


def encode_stack(program):
    opcodes = {"iconst": 1, "iadd": 2, "isub": 3, "idup": 4, "iswap": 5,
               "ipop": 6, "ijump": 7, "ibranchz": 8, "ibranchnz": 9,
               "ireturn": 10}
    instructions = program["instructions"]
    out = struct.pack("<4sHHIHH", b"DSVM", 1, 16, len(instructions), 12, 0)
    for inst in instructions:
        targets = inst.get("targets", [])
        out += struct.pack("<BBHHHi", opcodes[inst["op"]], 0,
                           *(targets + [0xFFFF] * (2 - len(targets))), 0,
                           inst.get("imm", 0))
    return out


# ---------------------------------------------------------------------------
# Mutation classes.  Each returns (payload, label) or None when not applicable.
# ---------------------------------------------------------------------------
def _json(data):
    try:
        return json.loads(data.decode("utf-8"))
    except Exception:
        return None


def m_empty(data, rng, family):
    return b"", "empty"


def m_truncate(data, rng, family):
    if len(data) < 4:
        return None
    cut = rng.randint(1, max(1, len(data) - 1))
    return data[:cut], "truncate@%d" % cut


def m_trailing(data, rng, family):
    return data + b"\x00\xff\x00trailing-bytes", "trailing-bytes"


def m_byte_flip(data, rng, family):
    if not data:
        return None
    position = rng.randrange(len(data))
    mutated = bytearray(data)
    mutated[position] ^= 1 << rng.randrange(8)
    return bytes(mutated), "bit-flip@%d" % position


def _value_end(text, start):
    """Index of the first ',' or close bracket after a JSON value at `start`."""
    depth = 0
    in_string = False
    escaped = False
    index = start
    while index < len(text):
        ch = text[index]
        if in_string:
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == '"':
                in_string = False
        elif ch == '"':
            in_string = True
        elif ch in "[{":
            depth += 1
        elif ch in "]}":
            if depth == 0:
                return index
            depth -= 1
        elif ch == "," and depth == 0:
            return index
        index += 1
    return index


def m_duplicate_key(data, rng, family):
    if family != "json":
        return None
    doc = _json(data)
    if not isinstance(doc, dict) or not doc:
        return None
    key = rng.choice(sorted(doc))
    text = data.decode("utf-8", "replace")
    marker = json.dumps(key)
    index = text.find(marker)
    if index < 0:
        return None
    colon = text.find(":", index + len(marker))
    if colon < 0:
        return None
    end = _value_end(text, colon + 1)
    if end <= colon + 1:
        return None
    pair = text[index:end]                      # "key": value
    return (text[:end] + "," + pair + text[end:]).encode("utf-8"), \
        "duplicate-key:%s" % key


def _number_tokens(text):
    """(start, end) of every bare JSON number token, ignoring strings."""
    tokens = []
    in_string = False
    escaped = False
    index = 0
    while index < len(text):
        ch = text[index]
        if in_string:
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == '"':
                in_string = False
            index += 1
            continue
        if ch == '"':
            in_string = True
            index += 1
            continue
        if ch.isdigit() or (ch == "-" and index + 1 < len(text) and text[index + 1].isdigit()):
            start_index = index
            index += 1
            while index < len(text) and (text[index].isdigit() or text[index] in ".eE+-"):
                index += 1
            tokens.append((start_index, index))
            continue
        index += 1
    return tokens


def _version_span(text):
    """(start, end) of the string value of the first "version" key."""
    marker = '"version"'
    key = text.find(marker)
    if key < 0:
        return None
    colon = text.find(":", key + len(marker))
    if colon < 0:
        return None
    open_quote = text.find('"', colon + 1)
    if open_quote < 0:
        return None
    close_quote = text.find('"', open_quote + 1)
    if close_quote < 0:
        return None
    return open_quote + 1, close_quote


def m_oversized_int(data, rng, family):
    if family != "json":
        return None
    text = data.decode("utf-8", "replace")
    tokens = _number_tokens(text)
    if not tokens:
        return None
    start_index, end_index = rng.choice(tokens)
    huge = "9" * 40
    return (text[:start_index] + huge + text[end_index:]).encode("utf-8"), \
        "oversized-int@%d" % start_index


def m_invalid_version(data, rng, family):
    if family != "json":
        return None
    text = data.decode("utf-8", "replace")
    span = _version_span(text)
    if span is None:
        return None
    start_index, end_index = span
    digits = "9" * 40
    return (text[:start_index] + digits + ".0.0" + text[end_index:]).encode("utf-8"), \
        "invalid-version"


def m_deep_nesting(data, rng, family):
    depth = 4000
    if family == "json":
        return (b"[" * depth + b"0" + b"]" * depth), "deep-nesting:%d" % depth
    if family == "sexp":
        return (b"(" * depth + b"Const 8 1" + b")" * depth), "deep-nesting:%d" % depth
    return None


def _find_json(doc, predicate, path=()):
    """Yield (path, value) for every dict/list value satisfying predicate."""
    if predicate(doc):
        yield path, doc
    if isinstance(doc, dict):
        for key, value in doc.items():
            yield from _find_json(value, predicate, path + (key,))
    elif isinstance(doc, list):
        for index, value in enumerate(doc):
            yield from _find_json(value, predicate, path + (index,))


def _replace(doc, path, value):
    if not path:
        return value
    head, rest = path[0], path[1:]
    if isinstance(head, int):
        doc[head] = _replace(doc[head], rest, value)
    else:
        doc[head] = _replace(doc[head], rest, value)
    return doc


def m_unknown_op(data, rng, family):
    if family != "json":
        return None
    doc = _json(data)
    if doc is None:
        return None
    candidates = list(_find_json(doc, lambda v: isinstance(v, dict)
                                 and isinstance(v.get("op"), str)))
    if not candidates:
        return None
    path, node = rng.choice(candidates)
    mutated = json.loads(json.dumps(doc))
    mutated_node = node
    if path:
        mutated = _replace(mutated, path, dict(node, op="zzz-unknown-op"))
    else:
        mutated = dict(node, op="zzz-unknown-op")
    return json.dumps(mutated).encode("utf-8"), "unknown-op:%s" % (node.get("op"),)


def m_wrong_arity(data, rng, family):
    if family != "json":
        return None
    doc = _json(data)
    if doc is None:
        return None
    candidates = list(_find_json(doc, lambda v: isinstance(v, dict)
                                 and isinstance(v.get("args", v.get("incoming")), list)
                                 and (v.get("args") or v.get("incoming"))))
    if not candidates:
        return None
    path, node = rng.choice(candidates)
    key = "args" if isinstance(node.get("args"), list) and node.get("args") else "incoming"
    values = list(node[key]) + list(node[key])[:1]   # duplicated operand
    mutated = json.loads(json.dumps(doc))
    if path:
        _replace(mutated, path, dict(node, **{key: values}))
    else:
        mutated = dict(node, **{key: values})
    return json.dumps(mutated).encode("utf-8"), "wrong-arity:%s" % key


def m_nul(data, rng, family):
    if len(data) < 3:
        return b"\x00", "nul-only"
    position = rng.randrange(len(data))
    return data[:position] + b"\x00" + data[position:], "nul@%d" % position


def m_invalid_utf8(data, rng, family):
    if family == "binary" or len(data) < 3:
        return None
    position = rng.randrange(1, len(data) - 1)
    return (data[:position] + b"\xff\xfe\x80" + data[position + 1:],
            "invalid-utf8@%d" % position)


def m_magic(data, rng, family):
    if family != "binary" or len(data) < 8:
        return None
    mutated = bytearray(data)
    mutated[rng.randrange(4)] ^= 0xFF
    return bytes(mutated), "corrupt-magic"


def m_size_lie(data, rng, family):
    if family != "binary" or len(data) < 16:
        return None
    mutated = bytearray(data)
    mutated[8:12] = struct.pack("<I", 0xFFFFFFF0)      # instruction count
    return bytes(mutated), "size-lie"


def m_unknown_opcode(data, rng, family):
    if family != "binary" or len(data) < 17:
        return None
    mutated = bytearray(data)
    mutated[16] = 0xFF                     # not one of the seven toy opcodes
    return bytes(mutated), "unknown-opcode"


# A class the contract forbids for JSON documents need not be forbidden for the
# byte-oriented S-expression grammar (which has no encoding contract). Such
# cases stay in the corpus summary as observations, not findings.
OBSERVATIONAL_OVERRIDES = {
    ("sexp", "invalid-utf8"),
    ("sexp", "nul"),
}

def _has_duplicate_key(data):
    text = data.decode("utf-8", "replace")
    duplicates = []

    def hook(pairs):
        seen = set()
        for key, _ in pairs:
            if key in seen:
                duplicates.append(key)
            seen.add(key)
        return dict(pairs)

    try:
        json.loads(text, object_pairs_hook=hook)
    except Exception:
        return False
    return bool(duplicates)


def _has_duplicate_top_level_key(data, key):
    if key is None:
        return False
    text = data.decode("utf-8", "replace")
    occurrences = []

    def hook(pairs):
        count = sum(1 for name, _ in pairs if name == key)
        occurrences.append(count)
        return dict(pairs)

    try:
        json.loads(text, object_pairs_hook=hook)
    except Exception:
        return False
    # object_pairs_hook fires bottom-up, so the ROOT object is the last call.
    return bool(occurrences) and occurrences[-1] >= 2


def _has_bare_oversized_number(data):
    text = data.decode("utf-8", "replace")
    return any(len(text[a:b]) >= 20 for a, b in _number_tokens(text))


def _has_oversized_version(data):
    text = data.decode("utf-8", "replace")
    span = _version_span(text)
    if span is None:
        return False
    return len(re.findall(r"\d{20,}", text[span[0]:span[1]])) > 0


def _has_adjacent_duplicate_argument(data):
    try:
        doc = json.loads(data.decode("utf-8", "replace"))
    except Exception:
        return False
    for _, node in _find_json(doc, lambda v: isinstance(v, dict)):
        for key in ("args", "incoming"):
            values = node.get(key)
            if isinstance(values, list):
                for left, right in zip(values, values[1:]):
                    if left == right:
                        return True
    return False


# A minimised payload must still exhibit the SAME defect class, not merely be
# accepted by the target (otherwise delta debugging can drift to an unrelated
# valid document).
PRESERVES = {
    "oversized-int": _has_bare_oversized_number,
    "invalid-version": _has_oversized_version,
    "unknown-op": lambda data: b"zzz-unknown-op" in data,
    "wrong-arity": _has_adjacent_duplicate_argument,
}


MUTATIONS = [
    ("empty", m_empty, True),
    ("truncate", m_truncate, True),
    ("trailing-bytes", m_trailing, True),
    ("duplicate-key", m_duplicate_key, True),
    ("oversized-int", m_oversized_int, True),
    ("invalid-version", m_invalid_version, True),
    ("deep-nesting", m_deep_nesting, True),
    ("unknown-op", m_unknown_op, True),
    ("wrong-arity", m_wrong_arity, True),
    ("nul", m_nul, True),
    ("invalid-utf8", m_invalid_utf8, True),
    ("corrupt-magic", m_magic, True),
    ("size-lie", m_size_lie, True),
    ("unknown-opcode", m_unknown_opcode, True),
    ("bit-flip", m_byte_flip, False),
]


def mutate_report_field(*path):
    def mutate(data, rng, family):
        report = json.loads(data)
        node = report
        for key in path[:-1]:
            node = node[key]
        node[path[-1]] = "fuzz-" + str(rng.getrandbits(64))
        return json.dumps(report).encode(), "report-" + path[-1]
    return mutate


REPLAY_MUTATIONS = [
    ("empty", m_empty, True),
    ("truncate", m_truncate, True),
    ("trailing-bytes", m_trailing, True),
    ("duplicate-key", m_duplicate_key, True),
    ("deep-nesting", m_deep_nesting, True),
    ("nul", m_nul, True),
    ("invalid-utf8", m_invalid_utf8, True),
    ("bit-flip", m_byte_flip, False),
    ("report-payload", mutate_report_field("artifacts", 0, "payload"), True),
    ("report-verdict", mutate_report_field("stages", -1, "verdict"), True),
    ("report-digest", mutate_report_field("digest"), True),
]


# ---------------------------------------------------------------------------
# Minimisation (byte-level delta debugging, bounded)
# ---------------------------------------------------------------------------
def minimise(payload, still_fails, budget=120):
    """Shrink `payload` while `still_fails(payload)` holds. Returns (data, probes)."""
    best = payload
    probes = 0
    chunk = max(1, len(best) // 2)
    while chunk >= 1 and probes < budget:
        index = 0
        removed = False
        while index < len(best) and probes < budget:
            candidate = best[:index] + best[index + chunk:]
            probes += 1
            if candidate and still_fails(candidate):
                best = candidate
                removed = True
            else:
                index += chunk
        if not removed:
            if chunk == 1:
                break
            chunk //= 2
    return best, probes


# ---------------------------------------------------------------------------
# Targets
# ---------------------------------------------------------------------------
class Target:
    def __init__(self, name, extension, project_name, seeds, command, family,
                 env=None, cwd_mode="scratch", shim_mode=None):
        self.name = name
        self.extension = extension
        self.project_name = project_name
        self.seeds = seeds            # list of (label, bytes)
        self.command = command        # callable(driver, payload_path, project) -> argv
        self.family = family
        self.env = env or {}
        self.cwd_mode = cwd_mode
        self.shim_mode = shim_mode


def target_specs(scratch, shim):
    """Build the target list; seeds are read from the repository fixtures."""
    specs = []

    def read(path):
        return (path.relative_to(DYNAMO_ROOT).as_posix(), path.read_bytes())

    ssa = EXAMPLES / "02-graphical-ssa" / "contracts" / "ssa.diamond.json"
    reg = EXAMPLES / "04-register-vm-lifting" / "contracts" / "register-program.json"
    stack = EXAMPLES / "03-stack-vm" / "contracts" / "stack-program.json"
    semantic = EXAMPLES / "09-wave-dialect" / "dialect.sem.json"
    sexp_seed = b'(Add 16 (Const 16 1) (Var 16 "x"))'

    specs.append(Target(
        "ssa-json", "json", "02-graphical-ssa", [read(ssa)] if ssa.exists() else [],
        lambda driver, path, project: [driver, "verify", "--program", path, project],
        "json", cwd_mode="project-contracts"))
    if reg.exists():
        specs.append(Target(
            "register-bytecode", "drvm", "04-register-vm-lifting",
            [("encoded-register-program", encode_register(json.loads(reg.read_text())))],
            lambda driver, path, project: [driver, "verify", "--register-bytecode",
                                           path, project],
            "binary"))
    if stack.exists():
        specs.append(Target(
            "stack-bytecode", "dsvm", "03-stack-vm",
            [("encoded-stack-program", encode_stack(json.loads(stack.read_text())))],
            lambda driver, path, project: [driver, "verify", "--stack-bytecode",
                                           path, project],
            "binary"))
    if semantic.exists():
        specs.append(Target(
            "semantic-model", "sem.json", "09-wave-dialect", [read(semantic)],
            lambda driver, path, project: [driver, "semantic", path],
            "json"))
    if shim is not None:
        specs.append(Target(
            "sexp", "sexp", None, [("canonical-sexp", sexp_seed)],
            lambda driver, path, project: [str(shim), "sexp", path],
            "sexp", shim_mode="sexp"))
        if semantic.exists():
            specs.append(Target(
                "semantic-model-shim", "sem.json", None, [read(semantic)],
                lambda driver, path, project: [str(shim), "semantic-model", path],
                "json", shim_mode="semantic-model"))
    return specs


# ---------------------------------------------------------------------------
# Driver
# ---------------------------------------------------------------------------
def prepare_project(spec, scratch):
    if spec.project_name is None:
        return None
    source = EXAMPLES / spec.project_name
    if not source.is_dir():
        return None
    destination = scratch / ("project-" + spec.name)
    if not destination.exists():
        shutil.copytree(source, destination)
    return destination


def payload_path(spec, project, scratch, payload):
    """Write the payload where the target expects to read it."""
    if spec.cwd_mode == "project-contracts" and project is not None:
        path = project / "contracts" / ("fuzz-input." + spec.extension)
    else:
        path = scratch / ("payload." + spec.extension)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(payload)
    return path


def replay_target(driver, scratch, env):
    project = EXAMPLES / "14-strict-schedule"
    result = subprocess.run([driver, "execute", str(project)], cwd=scratch,
                            env=env, capture_output=True, timeout=TIMEOUT)
    if result.returncode:
        raise ValueError("could not generate replay seed: " +
                         first_error(result.stderr.decode(errors="replace")))
    path = scratch / "replay-seed.json"
    path.write_bytes(result.stdout)
    outcome, detail = run([driver, "execute", "--replay", str(path)], scratch, env=env)
    if outcome != Result.ACCEPTED:
        raise ValueError("unmodified replay seed failed: " + detail)
    return Target("strict-replay", "json", None, [("14-strict-schedule", result.stdout)],
                  lambda driver, path, project: [driver, "execute", "--replay", path],
                  "json")


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--seed", type=lambda v: int(v, 0), default=DEFAULT_SEED,
                        help="master seed (decimal or 0x...); printed at start")
    parser.add_argument("--per-class", type=int, default=3,
                        help="cases per (target, mutation class) [3]")
    parser.add_argument("--targets", nargs="+", default=None,
                        help="subset of: ssa-json register-bytecode stack-bytecode "
                              "semantic-model semantic-model-shim sexp strict-replay")
    parser.add_argument("--driver", default=str(DRIVER))
    parser.add_argument("--host-binary", default=os.environ.get("DYNAMO_HOST_BINARY"))
    parser.add_argument("--semantic-binary",
                         default=os.environ.get("DYNAMO_SEMANTIC_BINARY"))
    parser.add_argument("--execute-binary",
                        default=os.environ.get("DYNAMO_EXECUTE_BINARY"))
    parser.add_argument("--corpus", default=str(Path.cwd() / "fuzz-corpus"),
                        help="directory for minimised finding payloads")
    parser.add_argument("--cxx-flags", default="",
                        help="extra compiler flags for the shim, e.g. "
                             "'-fsanitize=address,undefined'")
    parser.add_argument("--keep-scratch", action="store_true")
    args = parser.parse_args(argv)
    if args.per_class <= 0:
        parser.error("--per-class must be positive")
    args.driver = str(Path(args.driver).resolve())

    rng = random.Random(args.seed)
    scratch = Path(tempfile.mkdtemp(prefix="dynamo-fuzz-"))
    corpus = Path(args.corpus)
    corpus.mkdir(parents=True, exist_ok=True)

    print("=== dynamo input fuzz harness ===")
    print("master seed : %d (0x%x)" % (args.seed, args.seed))
    print("per class   : %d" % args.per_class)
    print("driver      : %s" % args.driver)
    print("host binary : %s" % (args.host_binary or "(unset: driver will look beside itself)"))
    print("corpus      : %s" % corpus)
    print("scratch     : %s%s" % (scratch, " (kept)" if args.keep_scratch else ""))
    print()

    env = os.environ.copy()
    if args.host_binary:
        env["DYNAMO_HOST_BINARY"] = str(Path(args.host_binary).resolve())
    if args.semantic_binary:
        env["DYNAMO_SEMANTIC_BINARY"] = str(Path(args.semantic_binary).resolve())
    if args.execute_binary:
        env["DYNAMO_EXECUTE_BINARY"] = str(Path(args.execute_binary).resolve())

    findings = 0
    written = set()
    skipped = []
    totals = {}
    try:
        shim = None
        if args.targets is None or {"sexp", "semantic-model-shim"}.intersection(args.targets):
            try:
                shim = build_shim(scratch, tuple(args.cxx_flags.split()))
                print("shim        : %s" % shim)
            except Exception as exc:                       # noqa: BLE001 - reported
                skipped.append("sexp: shim unavailable (%s)" % str(exc).splitlines()[0])

        specs = target_specs(scratch, shim)
        if args.targets is None or "strict-replay" in args.targets:
            try:
                specs.append(replay_target(args.driver, scratch, env))
            except (OSError, ValueError, subprocess.TimeoutExpired) as exc:
                if args.targets is not None or args.execute_binary:
                    print("strict-replay: %s" % exc, file=sys.stderr)
                    return 1
                skipped.append("strict-replay: %s" % exc)
        selected = args.targets or [s.name for s in specs]
        specs = [s for s in specs if s.name in selected]
        for name in selected:
            if not any(s.name == name for s in specs):
                skipped.append("%s: no fixture or target unavailable" % name)

        for spec in specs:
            if not spec.seeds:
                skipped.append("%s: no seed fixture" % spec.name)
                continue
            project = prepare_project(spec, scratch)
            if spec.project_name is not None and project is None and \
                    spec.cwd_mode == "project-contracts":
                skipped.append("%s: project fixture missing" % spec.name)
                continue
            if spec.name != "sexp" and not os.path.isfile(args.driver):
                skipped.append("%s: driver not found" % spec.name)
                continue

            print("--- target %s ---" % spec.name)
            counts = {Result.ACCEPTED: 0, Result.REFUSED: 0,
                      Result.CRASHED: 0, Result.TIMED_OUT: 0}
            mutations = REPLAY_MUTATIONS if spec.name == "strict-replay" else MUTATIONS
            for seed_label, seed_payload in spec.seeds:
                for name, mutate, must_refuse in mutations:
                    for _ in range(args.per_class):
                        mutated = mutate(seed_payload, rng, spec.family)
                        if mutated is None:
                            continue
                        payload, label = mutated

                        def execute(data):
                            path = payload_path(spec, project, scratch, data)
                            command = spec.command(args.driver, str(path), str(project)
                                                   if project else "")
                            return run(command, scratch, env=env)

                        result, detail = execute(payload)
                        counts[result] += 1
                        key = "%s/%s" % (spec.name, label)
                        totals.setdefault(key, {}).setdefault(result, 0)
                        totals[key][result] += 1

                        must = must_refuse and (
                            spec.family, name) not in OBSERVATIONAL_OVERRIDES
                        finding = result in (Result.CRASHED, Result.TIMED_OUT) or (
                            must and result == Result.ACCEPTED)
                        if not finding:
                            continue
                        finding_class = ("%s-but-must-refuse" % result
                                         if result == Result.ACCEPTED else result)

                        preserve = PRESERVES.get(name)
                        if name == "duplicate-key":
                            dup_key = label.split(":", 1)[1] if ":" in label else None
                            preserve = lambda data, key=dup_key: \
                                _has_duplicate_top_level_key(data, key)

                        def still_fails(data, spec=spec, project=project,
                                        finding_class=finding_class,
                                        preserve=preserve):
                            if preserve is not None and not preserve(data):
                                return False
                            again, _ = execute(data)
                            if again in (Result.CRASHED, Result.TIMED_OUT):
                                return True
                            return finding_class.endswith("must-refuse") and \
                                again == Result.ACCEPTED

                        if name.startswith("report-") or (
                                preserve is not None and not preserve(payload)):
                            minimal, probes = payload, 0
                        else:
                            minimal, probes = minimise(payload, still_fails)
                        digest = hashlib.sha256(minimal).hexdigest()[:16]
                        out = corpus / ("%s-%s.%s" % (spec.name, digest, spec.extension))
                        if (spec.name, digest) in written:
                            continue
                        written.add((spec.name, digest))
                        out.write_bytes(minimal)
                        print("  FINDING %-24s %-30s %s" % (label, finding_class, detail))
                        record = {
                            "target": spec.name,
                            "mutation": name,
                            "label": label,
                            "result": result,
                            "finding_class": finding_class,
                            "detail": detail,
                            "seed_label": seed_label,
                            "master_seed": args.seed,
                            "original_sha256": hashlib.sha256(payload).hexdigest(),
                            "minimised_sha256": hashlib.sha256(minimal).hexdigest(),
                            "original_bytes": len(payload),
                            "minimised_bytes": len(minimal),
                            "shrink_probes": probes,
                            "path": str(out),
                        }
                        with (corpus / "MANIFEST.jsonl").open("a", encoding="utf-8") as handle:
                            handle.write(json.dumps(record, sort_keys=True) + "\n")
                        print("    minimised %d -> %d bytes, %d probes -> %s"
                              % (len(payload), len(minimal), probes, out))
                        findings += 1
                        if findings >= 25:
                            print("  stopping after 25 findings")
                            break
                    if findings >= 25:
                        break
                if findings >= 25:
                    break
            print("  refused=%d accepted=%d crashed=%d timed_out=%d"
                  % (counts[Result.REFUSED], counts[Result.ACCEPTED],
                     counts[Result.CRASHED], counts[Result.TIMED_OUT]))

        print("\n--- summary by mutation class ---")
        for key in sorted(totals):
            row = totals[key]
            print("  %-46s refused=%-4d accepted=%-4d crashed=%-3d timed_out=%d"
                  % (key, row.get(Result.REFUSED, 0), row.get(Result.ACCEPTED, 0),
                     row.get(Result.CRASHED, 0), row.get(Result.TIMED_OUT, 0)))
        if skipped:
            print("\nskipped (a skip is not a pass):")
            for line in skipped:
                print("  - " + line)
        print("\nfindings: %d%s" % (findings, "" if findings else " (no crash, no timeout, "
                                     "no must-refuse input accepted)"))
        print("note: a clean run is sampled evidence over %d seeds, "
              "not a proof of parser robustness."
              % sum(len(s.seeds) for s in specs))
    finally:
        if args.keep_scratch:
            print("\nscratch kept: %s" % scratch)
        else:
            shutil.rmtree(scratch, ignore_errors=True)

    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
