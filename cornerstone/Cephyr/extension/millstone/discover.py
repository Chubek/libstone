"""Derive managed runtime bindings from Millstone's C declaration conventions."""
import json
from pathlib import Path
import subprocess
import tempfile

from pycparser import c_ast, c_generator, c_parser

from adapters import identifier


# Only type spellings are used here. The real compiler supplies layouts.
PRELUDE = """
typedef unsigned long size_t;
typedef long ptrdiff_t;
typedef long double max_align_t;
typedef long intptr_t;
typedef unsigned long uintptr_t;
typedef int bool;
typedef struct _FILE FILE;
""" + "".join(f"typedef {sign}int {prefix}int{bits}_t;\n"
              for bits in (8, 16, 32, 64)
              for sign, prefix in (("", ""), ("unsigned ", "u")))


def declarations(header, cc, prefix):
    with tempfile.TemporaryDirectory() as tmp:
        # Keep host libc extensions out of the parser. Quoted kernel includes
        # and header guards still go through the project's C preprocessor.
        for stem in ("ctype errno inttypes limits math stdbool stddef stdint "
                     "stdio stdlib string time assert stdalign float").split():
            (Path(tmp) / (stem + ".h")).touch()
        source = subprocess.check_output(
            [cc, "-E", "-P", "-std=c11", "-nostdinc", "-I", tmp,
             "-I", str(header.parent), "-x", "c", str(header)], text=True)
    try:
        tree = c_parser.CParser().parse(PRELUDE + source, filename=str(header))
    except c_parser.ParseError as error:
        raise ValueError(str(error)) from error

    render = c_generator.CGenerator().visit
    fields, functions = {}, {}
    for node in tree.ext:
        if isinstance(node, c_ast.Typedef) and node.name == prefix + "t":
            struct = node.type.type
            if isinstance(struct, c_ast.Struct):
                fields = {d.name: render(d.type) for d in struct.decls or []}
        if not isinstance(node, c_ast.Decl) or not isinstance(node.type, c_ast.FuncDecl):
            continue
        if not node.name.startswith(prefix) or not node.type.args or "static" in node.storage:
            continue
        params = node.type.args.params
        if any(isinstance(p, c_ast.EllipsisParam) for p in params):
            continue
        args = tuple(render(p.type) for p in params)
        functions[node.name[len(prefix):]] = (render(node.type.type), *(() if args == ("void",) else args))
    return fields, functions


def infer(name, header, cc):
    prefix = "mulib_" + identifier(name) + "_"
    typ = prefix + "t"
    ptr = typ + " *"
    fields, funcs = declarations(header, cc, prefix)
    ops = {}
    kernel = dict(name=name, type=typ, ownership="managed", pointer=False, state="")

    def expect(op, *signature):
        if funcs.get(op) != signature:
            raise ValueError(f"{header}: expected {prefix}{op} {signature}, got {funcs.get(op)}")
        return prefix + op

    def add(op, argc, body, result="i64"):
        if op in ops:
            raise ValueError(f"{header}: duplicate operation {op}")
        ops[op] = dict(arguments=["handle"] + ["i64"] * argc, returns=result, body=body)

    if name == "arena":
        # The arena owns all cells. Never expose a raw allocator pointer.
        expect("init", "void", ptr, "size_t")
        expect("reset", "void", ptr)
        expect("alloc", "void *", ptr, "size_t")
        kernel.update(init="mulib_arena_init(&self, 4096);", destroy="mulib_arena_reset(&self);",
                      state="std::vector<Word *> cells;", size="cells.size()")
        add("Alloc", 1, """auto *cell = static_cast<Word *>(mulib_arena_alloc(&self, sizeof(Word)));
require(cell != nullptr);
*cell = x;
cells.push_back(cell);
return cells.size() - 1;""")
        add("Reset", 0, "cells.clear(); mulib_arena_reset(&self);", "void")
        add("Get", 1, "return *cells.at(x);")
        add("Set", 2, "*cells.at(x) = y;", "void")
        return kernel, ops

    stride = False
    if funcs.get("create") == (ptr,):
        destroy = expect("destroy", "void", ptr)
        init = f"self = {prefix}create(); if (!self) throw std::bad_alloc();"
        if "set_stride" in funcs:
            setter = expect("set_stride", "int", ptr, "size_t")
            init += f" if (!{setter}(self, sizeof(Word))) {{ {destroy}(self); throw std::bad_alloc(); }}"
            stride = True
        kernel.update(pointer=True, init=init, destroy=f"{destroy}(self);")
        ref, member = "self", "self->"
    else:
        destroy = expect("free", "void", ptr)
        stride = funcs.get("init") == ("void", ptr, "size_t") and fields.get("stride") == "size_t"
        expect("init", "void", ptr, *(["size_t"] if stride else []))
        arg = ", sizeof(Word)" if stride else ""
        kernel.update(init=f"{prefix}init(&self{arg});", destroy=f"{destroy}(&self);")
        ref, member = "&self", "self."

    size = next((f for f in ("length", "size") if fields.get(f) == "size_t"), None)
    if not size:
        raise ValueError(f"{header}: no size_t length or size field")
    kernel["size"] = member + size

    if name == "map":
        # Keys are duplicated by Millstone. Values belong to this adapter.
        expect("get", "int", "const " + ptr, "const char *", "void **")
        expect("set", "int", ptr, "const char *", "void *")
        expect("remove", "int", ptr, "const char *")
        kernel["destroy"] = ("for (size_t i = 0; i < self.length; ++i) { "
                             "delete static_cast<Word *>(self.items[i].value); } " + kernel["destroy"])
        lookup = """auto key = std::to_string(x);
void *ptr = nullptr;
int exists = mulib_map_get(&self, key.c_str(), &ptr);
auto *slot = static_cast<Word *>(ptr);
"""
        add("Get", 1, lookup + "found(exists); return *slot;")
        add("Set", 2, lookup + """if (exists) *slot = y;
else {
    auto cell = std::make_unique<Word>(y);
    require(mulib_map_set(&self, key.c_str(), cell.get()));
    cell.release();
}""", "void")
        add("Remove", 1, lookup + """if (!exists) return 0;
mulib_map_remove(&self, key.c_str());
delete slot;
return 1;""")
        return kernel, ops

    # A byte-stride container copies one Word per push/pop. Pair the two
    # directions by suffix so declaration order cannot change deque ordering.
    for op, signature in funcs.items():
        if stride and (op == "push" or op.startswith("push_")):
            expect(op, "int", ptr, "const void *")
            suffix = op[4:]
            pop = expect("pop" + suffix, "int", ptr, "void *")
            label = suffix.title().replace("_", "")
            add("Push" + label, 1, f"require({prefix}{op}({ref}, &x));", "void")
            add("Pop" + label, 0, f"Word out; found({pop}({ref}, &out)); return out;")
        elif stride and op == "at":
            expect(op, "void *", ptr, "size_t")
            slot = (f"auto *slot = static_cast<Word *>({prefix}at({ref}, x)); "
                    'if (!slot) throw std::out_of_range("invalid index"); ')
            add("Get", 1, slot + "return *slot;")
            add("Set", 2, slot + "*slot = y;", "void")
        elif op == "add" and signature == ("int", ptr, "int64_t"):
            add("Add", 1, f"require({prefix}add({ref}, x));", "void")
        elif op == "set" and signature == ("int", ptr, "int64_t", "uint64_t"):
            add("Set", 2, f"require({prefix}set({ref}, x, std::bit_cast<uint64_t>(y)));", "void")
        elif op == "get" and signature == ("int", "const " + ptr, "int64_t", "uint64_t *"):
            add("Get", 1, f"uint64_t bits; found({prefix}get({ref}, x, &bits)); return std::bit_cast<Word>(bits);")
        elif op == "remove" and signature == ("int", ptr, "int64_t", "uint64_t *"):
            add("Remove", 1, f"return {prefix}remove({ref}, x, nullptr);")
        elif (len(signature) in (2, 3, 4) and signature[0] in ("int", "int64_t", "void")
              and signature[1] in (ptr, "const " + ptr)
              and all(t == "int64_t" for t in signature[2:])
              and op not in ("init", "free", "destroy", "reset", "create", "size")):
            argc = len(signature) - 2
            args = ", ".join([ref, *"xy"[:argc]])
            call = f"{prefix}{op}({args});"
            label = op.title().replace("_", "")
            if signature[0] == "void":
                add(label, argc, call, "void")
            else:
                add(label, argc, "return " + call)
    if not ops:
        raise ValueError(f"{header}: no compatible managed operations")
    return kernel, ops


def emit(directory, name, kernel, operations):
    """Write deterministic TOML accepted by the same loader as overrides."""
    lines = ["# Generated from Millstone C declarations.", "[kernel]"]
    for key, value in kernel.items():
        lines.append(f"{key} = {json.dumps(value)}")
    for op, spec in operations.items():
        lines.extend(["", f"[operations.{identifier(op)}]"])
        for key, value in spec.items():
            lines.append(f"{key} = {json.dumps(value)}")
    directory.mkdir(parents=True, exist_ok=True)
    (directory / f"{name}.toml").write_text("\n".join(lines) + "\n")
