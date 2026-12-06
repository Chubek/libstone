#!/usr/bin/env python3
"""C header -> declarative spec -> native Tilly domainlet, in one build step.

For every kernel declared in `kernel-domainlets.json`:

  1. Cephyr (`--emit-interface=sexp`) resolves the header and reports the
     ordered parameters and resolved C types of each function it declares.
  2. Those declarations become a declarative spec: `specs/<name>.domain`.
  3. The host C compiler builds a typed adapter that re-checks the signature
     against the header and marshals Tilly values.
  4. The spec and adapter are rendered as an ordinary Tilly form module.

Running it alone produces a loadable domainlet directory:

    python3 sscripts/kernel_domainlet.py --manifest kernel-domainlets.json \
        --output domainlets

`scripts/gen_domainlets.pl` invokes it during the build and folds the result
into `domainlets/index.json`. Header paths in a generated spec are relative to
the repository root. Only Perl-free, Cephyr-only inputs are needed.
"""

import argparse
import hashlib
import json
import os
import re
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile

VERSION = "2.0.0"
TILLY = Path(__file__).resolve().parents[1]
ROOT = TILLY.parents[1]
TOKEN = re.compile(r'\(|\)|"(?:[^"\\]|\\.)*"|[^\s()"]+')
IDENT = re.compile(r"[A-Za-z_][A-Za-z_0-9]*")
INTEGERS = {
    "char", "signed-char", "unsigned-char", "short", "unsigned-short",
    "int", "unsigned-int", "long", "unsigned-long", "long-long",
    "unsigned-long-long",
}
SCALARS = {t.replace("-", " ") for t in INTEGERS} | {"float", "double"}
RESERVED = set("""and break do else elseif end false for function goto if in
local nil not or repeat return then true until while env argument resolve f
native_call library domainlet constants""".split())


class Failure(Exception):
    pass


def parse_interface(text):
    root, end = [], 0
    stack = [root]
    for token in TOKEN.finditer(text):
        if text[end:token.start()].strip():
            raise Failure("invalid Cephyr interface token")
        end = token.end()
        word = token.group()
        if word == "(":
            node = []
            stack[-1].append(node)
            stack.append(node)
        elif word == ")":
            if len(stack) == 1:
                raise Failure("unbalanced Cephyr interface")
            stack.pop()
        else:
            stack[-1].append(json.loads(word) if word.startswith('"') else word)
    if (text[end:].strip() or len(stack) != 1 or len(root) != 1
            or root[0][:2] != ["interface", "1"]):
        raise Failure("expected a Cephyr interface version 1 document")
    return root[0]


def entries(node, key):
    return [child[1:] for child in node if isinstance(child, list) and child[:1] == [key]]


def only(node, key):
    found = entries(node, key)
    if len(found) != 1:
        raise Failure(f"expected exactly one '{key}' in the Cephyr interface")
    return found[0]


def scalar(node):
    if isinstance(node, list):
        if node[:1] == ["integer"] and node[1] in INTEGERS:
            return node[1].replace("-", " ")
        if node[:1] == ["real"] and node[1] in ("float", "double"):
            return node[1]
    raise Failure("unsupported C type; expected an integer, float or double")


def parameters(fn, span):
    proto, = only(fn, "type")
    if only(proto, "prototype") != ["true"] or only(proto, "variadic") != ["false"]:
        raise Failure("requires a fixed, non-variadic prototype")
    types, names = only(proto, "parameters"), only(fn, "parameter-names")
    if len(types) != len(names):
        raise Failure("parameter count mismatch")
    if span:
        pointer, length = span
        if pointer not in names or names[names.index(pointer) + 1:names.index(pointer) + 2] != [length]:
            raise Failure(f"byte span must be adjacent (pointer, length) as {pointer}, {length}")
    out = []
    for name, ty in zip(names, types):
        if span and name == length:
            if not scalar(ty).startswith("unsigned "):
                raise Failure(f"byte-span length '{length}' must be size_t")
            continue
        if span and name == pointer:
            if ty[:1] != ["pointer"] or only(ty, "pointee") != [["qualified", ["qualifiers", "const"], "void"]]:
                raise Failure(f"byte-span pointer '{pointer}' must be const void *")
            kind = "bytes"
        else:
            kind = scalar(ty)
        if not IDENT.fullmatch(name) or name in RESERVED or name in {p["name"] for p in out}:
            index = len(out) + 1
            while f"arg{index}" in names or f"arg{index}" in {p["name"] for p in out}:
                index += 1
            name = f"arg{index}"
        out.append({"name": name, "type": kind, **({"length": length} if kind == "bytes" else {})})
    return out, scalar(only(proto, "result")[0]), proto


def declared_in(fn, header):
    sites = entries(only(fn, "declarations"), "site")
    return any(Path(only(site, "file")[0]).resolve() == header for site in sites)


def registry_defines(header):
    registry = TILLY / "kernels/registry.json"
    if header.parent != ROOT / "millstone/kernels" or not registry.is_file():
        return []
    try:
        kernels = json.loads(registry.read_text())["kernels"]
    except (ValueError, KeyError):
        return []
    return next((k.get("impl", []) for k in kernels if k.get("header") == header.name), [])


def extract(entry, cephyr):
    """Run Cephyr over one header and return a declarative spec."""
    header = entry["header"]
    defines = entry.get("defines") or registry_defines(header)
    if not all(isinstance(m, str) and IDENT.fullmatch(m) for m in defines):
        raise Failure("implementation macros must be C identifiers")
    spans = entry.get("byte_spans") or {}
    for symbol, span in spans.items():
        if not IDENT.fullmatch(symbol) or not (isinstance(span, list) and len(span) == 2
                                               and all(IDENT.fullmatch(s) for s in span)):
            raise Failure(f"invalid byte span for '{symbol}'")
    wanted = entry.get("functions")
    command = [cephyr, "-x", "c", "--emit-interface=sexp", str(header)]
    try:
        text = subprocess.run(command, capture_output=True, text=True, check=True).stdout
    except subprocess.CalledProcessError as exc:
        raise Failure(f"Cephyr failed on {header}: {exc.stderr.strip() or exc}") from exc
    document = parse_interface(text)
    functions = {}
    for fn in entries(document, "function"):
        symbol = fn[0]
        if (wanted and symbol not in wanted) or not declared_in(fn, header):
            continue
        try:
            args, result, _ = parameters(fn, spans.get(symbol))
        except Failure as exc:
            raise Failure(f"{symbol}: {exc}") from exc
        functions[symbol] = {"parameters": args, "returns": result}
    missing = (set(wanted or []) | set(spans)) - set(functions)
    if missing:
        raise Failure("no matching declaration for " + ", ".join(sorted(missing)))
    if not functions:
        raise Failure(f"{header.name} declares no supported function")
    name = entry["name"]
    try:
        source = header.relative_to(ROOT).as_posix()
    except ValueError:
        source = str(header)
    return {
        "schema": 1,
        "name": name,
        "description": entry.get("description") or f"Millstone kernel '{name}'",
        "kernel": {"header": source, "defines": list(defines), "functions": functions},
    }


def adapter_source(spec):
    """C adapter that re-checks each signature and marshals Tilly values."""
    lines = ['#include "tilly/TillyIntrin.h"', "#include <stdint.h>", "#include <float.h>"]
    for symbol, fn in sorted(spec["kernel"]["functions"].items()):
        args, result = fn["parameters"], fn["returns"]
        c_types = ["const void *, size_t" if p["type"] == "bytes" else p["type"] for p in args]
        wrapper = "tilly_domainlet_v1_" + symbol
        lines += [
            f"_Static_assert(_Generic(&{symbol}, {result} (*)({', '.join(c_types) or 'void'}): 1,",
            f'    default: 0), "regenerate the spec: {symbol} no longer matches");',
            f"tilly_status_t {wrapper}(tilly_executor_t *executor, const tilly_value_t *a,",
            "    size_t count, tilly_value_t *out, void *user) {",
            "    (void)executor; (void)user;",
            f"    if (count != {len(args)}) return TILLY_INVALID_ARGUMENT;",
        ]
        call = []
        for i, param in enumerate(args):
            var, kind = f"p{i}", param["type"]
            if kind == "bytes":
                lines.append(f"    if (a[{i}].kind != TILLY_VALUE_STRING) return TILLY_INVALID_ARGUMENT;")
                call += [f"a[{i}].as.string.data", f"a[{i}].as.string.size"]
            elif kind in ("float", "double"):
                lines += [
                    f"    if (a[{i}].kind != TILLY_VALUE_REAL && a[{i}].kind != TILLY_VALUE_INT)",
                    "        return TILLY_INVALID_ARGUMENT;",
                    f"    {kind} {var} = a[{i}].kind == TILLY_VALUE_REAL ? a[{i}].as.real",
                    f"        : (double)a[{i}].as.integer;",
                ]
                if kind == "float":
                    lines.append(f"    if ({var} > FLT_MAX || {var} < -FLT_MAX) return TILLY_LIMIT;")
                call.append(var)
            else:
                lines.append(f"    if (a[{i}].kind != TILLY_VALUE_INT) return TILLY_INVALID_ARGUMENT;")
                if kind.startswith("unsigned"):
                    lines.append(f"    if (a[{i}].as.integer < 0) return TILLY_LIMIT;")
                lines += [f"    {kind} {var} = ({kind})a[{i}].as.integer;",
                          f"    if ((int64_t){var} != a[{i}].as.integer) return TILLY_LIMIT;"]
                call.append(var)
        lines.append(f"    {result} value = {symbol}({', '.join(call) or 'void'});")
        if result.startswith("unsigned"):
            lines.append("    if ((uintmax_t)value > INT64_MAX) return TILLY_LIMIT;")
        if result in ("float", "double"):
            lines += ["    out->kind = TILLY_VALUE_REAL;", "    out->as.real = value;"]
        else:
            lines += ["    out->kind = TILLY_VALUE_INT;", "    out->as.integer = value;"]
        lines += ["    return TILLY_OK;", "}"]
    return "\n".join(lines) + "\n"


def compile_adapter(spec, output, compiler):
    header = ROOT / spec["kernel"]["header"]
    command = [*compiler, "-std=c11", "-fPIC", "-shared", "-Wl,-z,defs",
               "-I", str(TILLY / "include"), "-I", str(header.parent),
               *["-D" + macro for macro in spec["kernel"]["defines"]],
               "-include", str(header), "-x", "c", "-", "-lm"]
    with tempfile.TemporaryDirectory(dir=output) as stage:
        binary = Path(stage) / "adapter.so"
        try:
            subprocess.run([*command, "-o", str(binary)], input=adapter_source(spec),
                           text=True, capture_output=True, check=True)
        except subprocess.CalledProcessError as exc:
            raise Failure(f"cannot build the adapter for {spec['name']}: "
                          f"{exc.stderr.strip() or exc}") from exc
        digest = hashlib.sha256(binary.read_bytes()).hexdigest()[:32]
        filename = f"{spec['name']}-{digest}.so"
        os.replace(binary, output / filename)
    return filename


def lua_string(text):
    out = []
    for char in text:
        if char in '\\"':
            out.append("\\" + char)
        elif char == "\n":
            out.append("\\n")
        elif char == "\r":
            out.append("\\r")
        elif char == "\t":
            out.append("\\t")
        else:
            out.append(char)
    return '"' + "".join(out) + '"'


def render_module(spec, adapter, output):
    """Render the generated module: the same shape gen_domainlets.pl emits."""
    name, forms = spec["name"], spec["kernel"]["functions"]
    lines = [
        f"-- Generated by sscripts/kernel_domainlet.py {VERSION} from "
        f"{spec['kernel']['header']}.",
        "-- DO NOT EDIT.  Change kernel-domainlets.json and rebuild.",
        f"local library = (tilly_domainlet_dir or {lua_string(str(output))}) .. "
        f"{lua_string('/' + adapter)}",
        "local function native_call(symbol, ...)",
        "  return tilly_domainlet_call(library, symbol, ...)",
        "end",
        "local domainlet = {",
        f"  name = {lua_string(name)},",
        f"  description = {lua_string(spec['description'])},",
        "}",
        "local function argument(f, name)",
        "  local value = f.a[name]",
        f"  assert(value ~= nil, {lua_string(name + ': missing argument ')} .. name)",
        "  return value",
        "end",
        "local function resolve(value, env)",
        '  if type(value) == "string" and env ~= nil and env[value] ~= nil then',
        "    return env[value]",
        "  end",
        "  return value",
        "end",
        "return {",
        "  domainlet = domainlet,",
        "  forms = {",
    ]
    for symbol in sorted(forms):
        lines.append(f"    [{lua_string(symbol)}] = true,")
    lines += ["  },", "  options = {"]
    for symbol in sorted(forms):
        fields = [f"[{lua_string(p['name'])}] = \"expression\"" for p in forms[symbol]["parameters"]]
        if fields:
            lines.append(f"    [{lua_string(symbol)}] = {{ {', '.join(fields)} }},")
    lines += ["  },", "  lower = function(f)"]
    for symbol in sorted(forms):
        params = [p["name"] for p in forms[symbol]["parameters"]]
        lines += [f"    if f.op == {lua_string(symbol)} then", "      return function(env)"]
        lines += [f"        local {p} = resolve(argument(f, {lua_string(p)}), env)" for p in params]
        call = "".join(f", {p}" for p in params)
        lines += [f"        return native_call({lua_string('tilly_domainlet_v1_' + symbol)}{call})",
                  "      end", "    end"]
    lines += [f"    error({lua_string('domainlet ' + name + ': unknown form ')} .. tostring(f.op))",
              "  end,", "}", ""]
    return "\n".join(lines)


def write(path, text):
    """Write atomically, leaving an identical file untouched (no mtime churn)."""
    if path.is_file() and path.read_text() == text:
        return
    with tempfile.TemporaryDirectory(dir=path.parent) as stage:
        pending = Path(stage) / path.name
        pending.write_text(text)
        os.replace(pending, path)


def load_manifest(path):
    data = json.loads(path.read_text())
    if not isinstance(data, dict) or data.get("schema") != 1:
        raise Failure(f"{path}: manifest schema must be 1")
    kernels = data.get("kernels")
    if not isinstance(kernels, list) or not kernels:
        raise Failure(f"{path}: 'kernels' must be a non-empty list")
    found, seen = [], set()
    for item in kernels:
        if not isinstance(item, dict):
            raise Failure(f"{path}: kernel entries must be objects")
        name, header = item.get("name"), item.get("header")
        if not isinstance(name, str) or not re.fullmatch("[a-z][a-z0-9_]*", name):
            raise Failure(f"{path}: invalid kernel name {name!r}")
        if name in seen:
            raise Failure(f"{path}: duplicate kernel '{name}'")
        seen.add(name)
        resolved = (path.parent / header).resolve() if isinstance(header, str) else None
        if not resolved or not resolved.is_file():
            raise Failure(f"{path}: kernel '{name}' has no readable header")
        found.append({**item, "name": name, "header": resolved})
    return found


def remove_stale(previous, output, keep):
    """Drop modules the previous index lists as kernel domainlets, minus `keep`."""
    if not previous or not previous.is_file():
        return []
    try:
        index = json.loads(previous.read_text())
        domainlets = index.get("domainlets", [])
    except (ValueError, AttributeError):
        return []
    removed = []
    for entry in domainlets:
        if not isinstance(entry, dict) or entry.get("kind") != "kernel":
            continue
        if entry.get("name") in keep:
            continue
        for key in ("module", "adapter", "spec"):
            rel = entry.get(key)
            if not rel or not isinstance(rel, str) or ".." in rel:
                continue
            # Index paths are repository-relative; files live in `output`.
            path = output / (rel[len("domainlets/"):] if rel.startswith("domainlets/") else rel)
            if path.is_file():
                path.unlink()
                removed.append(rel)
    return removed


def find_cephyr(explicit):
    for candidate in (explicit, os.environ.get("TILLY_CEPHYR"),
                      shutil.which("cephyr"), ROOT / "build/cephyr-mir-make/cephyr"):
        if candidate and Path(candidate).is_file() and os.access(candidate, os.X_OK):
            return str(Path(candidate).resolve())
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--manifest", type=Path, help="declarative kernel manifest (JSON)")
    parser.add_argument("--header", type=Path, help="one C header, instead of a manifest")
    parser.add_argument("--name", help="domainlet name for --header")
    parser.add_argument("--function", action="append", help="select a function (repeatable)")
    parser.add_argument("--byte-span", action="append", default=[],
                        metavar="FUNCTION:POINTER:LENGTH",
                        help="bind a borrowed (const void *, size_t) input as one string")
    parser.add_argument("-D", dest="define", action="append", default=[], metavar="MACRO",
                        help="implementation switch for --header")
    parser.add_argument("--output", type=Path, required=True, help="domainlet directory")
    parser.add_argument("--specs", type=Path, help="spec directory (default: OUTPUT/specs)")
    parser.add_argument("--previous", type=Path, help="existing index.json, for stale cleanup")
    parser.add_argument("--cephyr", help="Cephyr driver (default: $TILLY_CEPHYR, PATH)")
    parser.add_argument("--cc", help="host C compiler (default: $CC or cc)")
    parser.add_argument("--quiet", action="store_true")
    opts = parser.parse_args()

    output = opts.output.resolve()
    specs = (opts.specs or output / "specs").resolve()
    try:
        if opts.manifest and opts.header:
            raise Failure("choose either --manifest or --header")
        if opts.manifest:
            wanted = load_manifest(opts.manifest.resolve())
        elif opts.header:
            spans = {}
            for item in opts.byte_span:
                parts = item.split(":")
                if len(parts) != 3 or not all(IDENT.fullmatch(p) for p in parts) or parts[0] in spans:
                    raise Failure(f"invalid or duplicate --byte-span {item}")
                spans[parts[0]] = parts[1:]
            header = opts.header.resolve()
            name = opts.name or re.sub("[^a-z0-9_]", "_", re.sub("^mulib-", "", header.stem).lower())
            if not re.fullmatch("[a-z][a-z0-9_]*", name):
                raise Failure("supply a valid --name")
            wanted = [{"name": name, "header": header, "functions": opts.function,
                       "byte_spans": spans, "defines": opts.define}]
        else:
            raise Failure("--manifest or --header is required")

        cephyr = find_cephyr(opts.cephyr)
        if not cephyr:
            if not opts.manifest:
                raise Failure("Cephyr not found; pass --cephyr or set TILLY_CEPHYR")
            print("kernel_domainlet: Cephyr not found; skipping kernel domainlets",
                  file=sys.stderr)
            print(json.dumps({"modules": [], "removed": [], "skipped": "cephyr"}))
            return 0

        compiler = shlex.split(opts.cc or os.environ.get("CC") or "cc")
        output.mkdir(parents=True, exist_ok=True)
        specs.mkdir(parents=True, exist_ok=True)
        modules = []
        for entry in wanted:
            spec = extract(entry, cephyr)
            name = spec["name"]
            write(specs / f"{name}.domain", json.dumps(spec, indent=2, sort_keys=True) + "\n")
            adapter = compile_adapter(spec, output, compiler)
            write(output / f"{name}.lua", render_module(spec, adapter, output))
            modules.append({
                "name": name,
                "kind": "kernel",
                "description": spec["description"],
                "source": spec["kernel"]["header"],
                "spec": (specs / f"{name}.domain").relative_to(output).as_posix(),
                "module": f"{name}.lua",
                "adapter": adapter,
                "forms": sorted(spec["kernel"]["functions"]),
            })
            if not opts.quiet:
                print(f"kernel_domainlet: {name} -> {output}/{name}.lua", file=sys.stderr)
        removed = remove_stale(opts.previous, output, {m["name"] for m in modules})
        if removed and not opts.quiet:
            print("kernel_domainlet: removed " + ", ".join(removed), file=sys.stderr)
        print(json.dumps({"modules": modules, "removed": removed}, indent=2, sort_keys=True))
        return 0
    except (OSError, ValueError, KeyError, TypeError, Failure) as exc:
        print(f"kernel_domainlet: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
