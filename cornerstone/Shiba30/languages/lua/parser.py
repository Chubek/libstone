#!/usr/bin/env python3
"""Validate Lua 5.4 source and project a Tree-sitter Lua syntax tree."""

import ctypes as C
from contextlib import closing
from ctypes.util import find_library
import re
import sys


TREE_MAGIC = b"SHIBA30-TREE/1\n"
CHECK_MAGIC = b"SHIBA30-CHECK/1\n"
NEWLINE = re.compile(rb"\r\n|\n\r|[\r\n]")


def library(name, signatures):
    path = find_library(name)
    if path is None:
        raise RuntimeError(f"shared library {name} is required")
    lib = C.CDLL(path)
    for symbol, result, *arguments in signatures:
        function = getattr(lib, symbol)
        function.restype = result
        function.argtypes = arguments
    return lib


def source_for_parsers(source):
    # Match luaL_loadfilex's optional UTF-8 BOM and initial # line while
    # preserving byte positions. Both are file headers, not Lua statements.
    prefix = 3 if source.startswith(b"\xef\xbb\xbf") else 0
    if source[prefix:prefix + 1] == b"#":
        newline = source.find(b"\n", prefix)
        prefix = len(source) if newline == -1 else newline
    return b" " * prefix + source[prefix:]


def line_offset(source, line):
    if line <= 1:
        return 0
    for newline in NEWLINE.finditer(source):
        line -= 1
        if line == 1:
            return newline.end()
    return len(source)


def lua_error(source):
    pointer = C.c_void_p
    lua = library("lua5.4", [
        ("luaL_newstate", pointer),
        ("luaL_loadbufferx", C.c_int, pointer, C.c_char_p, C.c_size_t, C.c_char_p, C.c_char_p),
        ("lua_tolstring", pointer, pointer, C.c_int, C.POINTER(C.c_size_t)),
        ("lua_close", None, pointer),
    ])
    state = lua.luaL_newstate()
    if not state:
        raise RuntimeError("could not create Lua state")
    try:
        # Text only, no standard libraries and no calls into the loaded chunk.
        status = lua.luaL_loadbufferx(state, source, len(source), b"=stdin", b"t")
        if status == 0:
            return None
        if status != 3:  # LUA_ERRSYNTAX
            raise RuntimeError(f"Lua could not load input (status {status})")
        size = C.c_size_t()
        message = C.string_at(lua.lua_tolstring(state, -1, C.byref(size)), size.value)
    finally:
        lua.lua_close(state)

    match = re.match(rb"stdin:(\d+): (.*)", message, flags=re.DOTALL)
    if match is None:
        return 0, message
    line, detail = match.groups()
    offset = len(source) if detail.endswith(b" near <eof>") else line_offset(source, int(line))
    return offset, detail


class Node(C.Structure):
    _fields_ = [
        ("context", C.c_uint32 * 4),
        ("id", C.c_void_p),
        ("tree", C.c_void_p),
    ]


class Cursor(C.Structure):
    _fields_ = [
        ("tree", C.c_void_p),
        ("id", C.c_void_p),
        ("context", C.c_uint32 * 3),
    ]


def tree_sitter():
    pointer = C.c_void_p
    cursor = C.POINTER(Cursor)
    return library("tree-sitter", [
        ("ts_parser_new", pointer),
        ("ts_parser_delete", None, pointer),
        ("ts_parser_set_language", C.c_bool, pointer, pointer),
        ("ts_parser_parse_string", pointer, pointer, pointer, C.c_char_p, C.c_uint32),
        ("ts_tree_root_node", Node, pointer),
        ("ts_tree_delete", None, pointer),
        ("ts_node_has_error", C.c_bool, Node),
        ("ts_node_is_error", C.c_bool, Node),
        ("ts_node_is_missing", C.c_bool, Node),
        ("ts_node_is_named", C.c_bool, Node),
        ("ts_node_type", C.c_char_p, Node),
        ("ts_node_start_byte", C.c_uint32, Node),
        ("ts_node_end_byte", C.c_uint32, Node),
        ("ts_tree_cursor_new", Cursor, Node),
        ("ts_tree_cursor_delete", None, cursor),
        ("ts_tree_cursor_current_node", Node, cursor),
        ("ts_tree_cursor_goto_first_child", C.c_bool, cursor),
        ("ts_tree_cursor_goto_next_sibling", C.c_bool, cursor),
        ("ts_tree_cursor_goto_parent", C.c_bool, cursor),
    ])


def postorder(ts, root):
    """Yield node IDs and direct child IDs without Python recursion."""
    cursor = ts.ts_tree_cursor_new(root)
    ref = C.byref(cursor)
    children = [[]]
    index = 0
    try:
        while True:
            while ts.ts_tree_cursor_goto_first_child(ref):
                children.append([])
            while True:
                yield index, ts.ts_tree_cursor_current_node(ref), children.pop()
                if not children:
                    return
                children[-1].append(index)
                index += 1
                if ts.ts_tree_cursor_goto_next_sibling(ref):
                    children.append([])
                    break
                ts.ts_tree_cursor_goto_parent(ref)
    finally:
        ts.ts_tree_cursor_delete(ref)


def hex_text(data):
    # Shiba node text must be NUL-free UTF-8; Lua source strings and comments
    # may contain arbitrary bytes. Ranges still refer to the unescaped input.
    text = data.decode("utf-8", "backslashreplace").replace("\0", r"\x00")
    return text.encode("utf-8").hex().encode("ascii") or b"-"


def write_error(out, protocol, offset, message):
    out.write(protocol + b"ERROR\t%d\t%s\n" % (offset, hex_text(message)))


def write_tree(ts, root, source, out):
    out.write(TREE_MAGIC + b"AST\n")
    with closing(postorder(ts, root)) as traversal:
        for index, node, children in traversal:
            kind = ts.ts_node_type(node) if ts.ts_node_is_named(node) else b"token"
            first = ts.ts_node_start_byte(node)
            last = ts.ts_node_end_byte(node)
            text = b"-"
            if kind == b"chunk":
                first, last = 0, len(source)
            elif not children or kind == b"string_content":
                text = hex_text(source[first:last])
            child_ids = b",".join(b"%d" % child for child in children) or b"-"
            out.write(b"N\t%s\t%d\t%d\t%s\t%s\n" % (kind, first, last, text, child_ids))
    out.write(b"R\t%d\n" % index)


def parse_tree(source, prepared, out):
    ts = tree_sitter()
    grammar = library("tree-sitter-lua", [("tree_sitter_lua", C.c_void_p)])
    parser = ts.ts_parser_new()
    if not parser:
        raise RuntimeError("could not create Tree-sitter parser")
    try:
        if not ts.ts_parser_set_language(parser, grammar.tree_sitter_lua()):
            raise RuntimeError("Tree-sitter Lua grammar ABI is incompatible with the runtime")
        tree = ts.ts_parser_parse_string(parser, None, prepared, len(prepared))
        if not tree:
            raise RuntimeError("Tree-sitter did not produce a tree")
        try:
            root = ts.ts_tree_root_node(tree)
            if ts.ts_node_has_error(root):
                with closing(postorder(ts, root)) as traversal:
                    for _, node, _ in traversal:
                        if ts.ts_node_is_error(node) or ts.ts_node_is_missing(node):
                            offset = ts.ts_node_start_byte(node)
                            break
                    else:
                        offset = ts.ts_node_start_byte(root)
                write_error(
                    out, TREE_MAGIC, offset,
                    b"Lua 5.4 accepted this chunk, but the Tree-sitter Lua grammar could not represent it",
                )
            else:
                write_tree(ts, root, source, out)
        finally:
            ts.ts_tree_delete(tree)
    finally:
        ts.ts_parser_delete(parser)


def main(check=False):
    protocol = CHECK_MAGIC if check else TREE_MAGIC
    try:
        source = sys.stdin.buffer.read()
        if not check and len(source) >= 1 << 32:
            raise RuntimeError("input exceeds the Tree-sitter byte range")
        prepared = source_for_parsers(source)
        out = sys.stdout.buffer
        error = lua_error(prepared)
        if error is not None:
            write_error(out, protocol, *error)
        elif check:
            out.write(CHECK_MAGIC + b"CHECKED\n")
        else:
            parse_tree(source, prepared, out)
    except (AttributeError, OSError, RuntimeError) as error:
        sys.exit(f"lua {('checker' if check else 'parser')}: {error}")


if __name__ == "__main__":
    main()
