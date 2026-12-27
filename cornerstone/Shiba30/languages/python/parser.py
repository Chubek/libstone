#!/usr/bin/env python3
"""Translate the installed CPython parser's module AST to Shiba30's wire format."""

import ast
import codecs
import json
import re
import sys
import warnings
from array import array
from bisect import bisect_right


FILENAME = "<stdin>"
LINE_ENDING = re.compile(rb"\r\n?|\n")
COOKIE = re.compile(rb"[ \t\f]*#[^\r\n]*?coding[:=][ \t]*([-\w.]+)")
BLANK_OR_COMMENT = re.compile(rb"[ \t\f]*(?:#|\Z)")


class SourceEncodingError(ValueError):
    def __init__(self, offset, message):
        super().__init__(message)
        self.offset = offset


def encoding_cookie(data, start):
    # CPython seeks a cookie on line two only when line one has no code.
    for _ in range(2):
        ending = LINE_ENDING.search(data, start)
        end = ending.start() if ending else len(data)
        match = COOKIE.match(data, start, end)
        if match:
            name = match[1].decode("ascii")
            # Match CPython's special UTF-8 and Latin-1 spelling rules,
            # including the names it normalizes before testing a BOM.
            normal = name[:12].lower().replace("_", "-")
            if normal == "utf-8" or normal.startswith("utf-8-"):
                name = "utf-8"
            for alias in ("latin-1", "iso-8859-1", "iso-latin-1"):
                if normal == alias or normal.startswith(alias + "-"):
                    name = "iso-8859-1"
                    break
            return name, match.start(1)
        if not ending or not BLANK_OR_COMMENT.match(data, start, end):
            break
        start = ending.end()
    return "utf-8", 0


class ByteMap:
    """Translate UTF-8 character boundaries without re-encoding legacy bytes."""

    def __init__(self, data, text, encoding, cookie):
        try:
            decoder_type = codecs.getincrementaldecoder(encoding)
        except LookupError as error:
            raise SourceEncodingError(cookie, f"no incremental decoder for {encoding!r}") from error
        decoder = decoder_type()
        _, initial_state = decoder.getstate()
        # Record a new pair only when original and UTF-8 offsets stop
        # advancing in step. Long ASCII stretches require no entries.
        self.utf8_ends = array("I", [0])
        self.original_ends = array("I", [0])
        start = utf8_end = character = 0
        for end, byte in enumerate(data, 1):
            try:
                decoded = decoder.decode(bytes((byte,)))
            except UnicodeError as error:
                raise SourceEncodingError(start, f"cannot incrementally decode {encoding!r}") from error
            pending, state = decoder.getstate()
            if (not decoded and len(pending) == end - start
                    and state == initial_state and byte not in b"\r\n"):
                continue
            # Reject shifts or lookahead that do not yield a unique boundary,
            # and transformations of physical newlines. CPython's byte parser
            # normalizes CR, LF and CRLF before decoding the source.
            newline = byte in b"\r\n" or decoded in ("\r", "\n")
            correct_newline = end == start + 1 and decoded == chr(byte)
            if (len(decoded) != 1 or pending or state != initial_state
                    or character >= len(text) or decoded != text[character]
                    or (newline and not correct_newline)):
                raise SourceEncodingError(start, f"source encoding {encoding!r} does not give exact byte spans")
            utf8_end += len(decoded.encode("utf-8"))
            if end - utf8_end != self.original_ends[-1] - self.utf8_ends[-1]:
                self.utf8_ends.append(utf8_end)
                self.original_ends.append(end)
            start = end
            character += 1
        if start != len(data) or character != len(text):
            raise SourceEncodingError(start, f"source encoding {encoding!r} does not give exact byte spans")

    def original(self, offset):
        segment = bisect_right(self.utf8_ends, offset) - 1
        return self.original_ends[segment] + offset - self.utf8_ends[segment]


class Source:
    def __init__(self, data):
        self.size = len(data)
        first = len(codecs.BOM_UTF8) if data.startswith(codecs.BOM_UTF8) else 0
        encoding, cookie = encoding_cookie(data, first)
        if first and encoding != "utf-8":
            raise SourceEncodingError(cookie, f"source encoding {encoding!r} conflicts with the UTF-8 BOM")
        try:
            codec = codecs.lookup(encoding)
            text = data.decode(encoding)
        except UnicodeDecodeError:
            raise
        except LookupError as error:
            raise SourceEncodingError(cookie, str(error)) from error
        except UnicodeError as error:
            raise SourceEncodingError(cookie, f"cannot decode Python source as {encoding!r}: {error}") from error

        self.byte_map = None
        if codec.name == "utf-8":
            self.utf8 = data
            self.parser_input = text[1:] if first else text
        else:
            try:
                self.utf8 = text.encode("utf-8")
                self.byte_map = ByteMap(data, text, encoding, cookie)
            except UnicodeEncodeError as error:
                raise SourceEncodingError(cookie, f"source encoding {encoding!r} did not decode to UTF-8 text") from error
            nul = self.utf8.find(b"\0")
            if nul != -1:
                raise SourceEncodingError(self.original(nul), "source code string cannot contain null bytes")
            # Let CPython's byte tokenizer apply the original encoding cookie.
            self.parser_input = data
        # Keep CR, LF and CRLF at their original widths, and do not split
        # on Unicode line separators inside strings.
        self.line_starts = [first]
        self.line_starts.extend(match.end() for match in LINE_ENDING.finditer(self.utf8, first))

    def utf8_position(self, line, column, *, characters=False):
        if not line or line < 1:
            return 0
        if line > len(self.line_starts):
            return len(self.utf8)
        start = self.line_starts[line - 1]
        end = self.line_starts[line] if line < len(self.line_starts) else len(self.utf8)
        if characters:
            line_text = self.utf8[start:end].decode("utf-8")
            column = len(line_text[:column].encode("utf-8"))
        return min(start + column, end)

    def original(self, offset):
        if self.byte_map is None:
            return offset
        if offset < len(self.utf8) and self.utf8[offset] & 0xc0 == 0x80:
            raise ValueError("CPython offset is not a UTF-8 character boundary")
        return self.byte_map.original(offset)

    def utf8_span(self, node):
        if not hasattr(node, "lineno"):
            return None
        begin = self.utf8_position(node.lineno, getattr(node, "col_offset", 0))
        end = begin
        if getattr(node, "end_lineno", None) is not None:
            end = self.utf8_position(node.end_lineno, node.end_col_offset)
        return begin, max(begin, end)


def node_text(node, source):
    if isinstance(node, ast.Constant):
        # Preserve Python literal spelling, including bytes, escape sequences
        # and large integers that cannot be converted to decimal safely.
        begin, end = source.utf8_span(node)
        return source.utf8[begin:end]
    fields = {}
    for name, value in ast.iter_fields(node):
        if isinstance(value, (str, int)):
            fields[name] = value
        elif isinstance(value, list) and value and all(isinstance(item, str) for item in value):
            fields[name] = value
    return json.dumps(fields, separators=(",", ":")).encode("ascii") if fields else b""


class Frame:
    def __init__(self, node, source, anchor):
        self.node = node
        self.children = ast.iter_child_nodes(node)
        self.child_ids = []
        span = source.utf8_span(node)
        self.span = (source.original(span[0]), source.original(span[1])) if span else None
        self.anchor = self.span[0] if self.span else anchor

    def include_child(self, child_id, span):
        self.child_ids.append(child_id)
        # For example, CPython's FunctionDef span does not start at its
        # decorators, but their spans must be contained in the wire tree.
        if self.span is None:
            self.span = span
        else:
            self.span = min(self.span[0], span[0]), max(self.span[1], span[1])


def emit_tree(tree, source):
    print("SHIBA30-TREE/1")
    print("AST")
    root = Frame(tree, source, source.original(source.line_starts[0]))
    root.span = (0, source.size)
    stack = [root]
    node_id = 0
    while stack:
        frame = stack[-1]
        child = next(frame.children, None)
        if child is not None:
            # CPython shares operator and context objects. Emit one record per
            # occurrence so that no child ID has multiple parents.
            stack.append(Frame(child, source, frame.anchor))
            continue
        stack.pop()
        begin, end = span = frame.span or (frame.anchor, frame.anchor)
        text = node_text(frame.node, source).hex() or "-"
        children = ",".join(map(str, frame.child_ids)) or "-"
        print(f"N\t{type(frame.node).__name__}\t{begin}\t{end}\t{text}\t{children}")
        if stack:
            stack[-1].include_child(node_id, span)
        node_id += 1
    print(f"R\t{node_id - 1}")


def error_record(protocol, offset, message):
    print(protocol)
    print(f"ERROR\t{offset}\t{message.encode('utf-8', 'backslashreplace').hex()}")


def main(check=False):
    if sys.implementation.name != "cpython" or sys.version_info < (3, 12):
        sys.exit("The Shiba30 Python profile requires CPython 3.12 or later.")

    sys.stdout.reconfigure(encoding="ascii", newline="\n")
    protocol = "SHIBA30-CHECK/1" if check else "SHIBA30-TREE/1"
    data = sys.stdin.buffer.read()
    nul = data.find(b"\0")
    if nul != -1:
        error_record(protocol, nul, "source code string cannot contain null bytes")
        return
    try:
        source = Source(data)
    except SourceEncodingError as error:
        error_record(protocol, error.offset, str(error))
        return
    except UnicodeDecodeError as error:
        error_record(protocol, error.start, f"cannot decode Python source as {error.encoding}")
        return

    compiling = False
    try:
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            tree = ast.parse(source.parser_input, filename=FILENAME, mode="exec")
            if check:
                compiling = True
                compile(tree, FILENAME, "exec", dont_inherit=True, optimize=0)
    except SyntaxError as error:
        # PEG parser errors report character columns, whereas errors raised
        # by compiling this AST use the byte columns stored in its nodes.
        offset = source.utf8_position(error.lineno, max(0, (error.offset or 1) - 1),
                                      characters=not compiling)
        try:
            offset = source.original(offset)
        except ValueError:
            offset = 0
        error_record(protocol, offset, error.msg)
        return
    except RecursionError:
        if not check:
            sys.exit("CPython AST recursion limit exceeded")
        print(protocol)
        print("INCOMPLETE")
        return

    if check:
        print(protocol)
        print("CHECKED")
    else:
        emit_tree(tree, source)


if __name__ == "__main__":
    main()
