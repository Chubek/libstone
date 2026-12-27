import ast
from pathlib import Path
import subprocess
import sys
import unittest


PROFILE = Path(__file__).resolve().parents[1]


def run(tool, source):
    return subprocess.run(
        [sys.executable, PROFILE / tool], input=source, capture_output=True, check=True
    ).stdout.decode("ascii").splitlines()


class PythonProfileTest(unittest.TestCase):
    def tree(self, data):
        lines = run("parser.py", data)
        self.assertEqual(lines[:2], ["SHIBA30-TREE/1", "AST"])
        nodes = []
        seen_children = set()
        for line in lines[2:-1]:
            record, kind, begin, end, text, children = line.split("\t")
            self.assertEqual(record, "N")
            begin, end = int(begin), int(end)
            self.assertTrue(0 <= begin <= end <= len(data))
            child_ids = [] if children == "-" else list(map(int, children.split(",")))
            for child in child_ids:
                self.assertTrue(0 <= child < len(nodes))
                self.assertNotIn(child, seen_children)
                seen_children.add(child)
                self.assertLessEqual(begin, nodes[child][1])
                self.assertLessEqual(nodes[child][2], end)
            text = "" if text == "-" else bytes.fromhex(text).decode("utf-8")
            nodes.append((kind, begin, end, text, child_ids))
        self.assertEqual(lines[-1], f"R\t{len(nodes) - 1}")
        self.assertEqual(nodes[-1][:3], ("Module", 0, len(data)))
        self.assertEqual(seen_children, set(range(len(nodes) - 1)))
        return nodes

    def test_ast_matches_cpython_order_and_kinds(self):
        data = (PROFILE / "examples/patterns.py").read_bytes()

        def postorder(node):
            for child in ast.iter_child_nodes(node):
                yield from postorder(child)
            yield type(node).__name__

        self.assertEqual(
            [node[0] for node in self.tree(data)],
            list(postorder(ast.parse(data))),
        )
        self.assertEqual(run("checker.py", data), ["SHIBA30-CHECK/1", "CHECKED"])

    def test_utf8_ranges_and_missing_locations(self):
        data = ("\ufeff@decorate\r\n"
                "def f(π):\r"
                "    return \"é\u2028\" + π + π\n").encode("utf-8")
        nodes = self.tree(data)
        decorator = next(node for node in nodes if node[3] == '{"id":"decorate"}')
        self.assertEqual(data[decorator[1]:decorator[2]], b"decorate")
        function = next(node for node in nodes if node[0] == "FunctionDef")
        self.assertEqual(function[1], decorator[1])
        literal = next(node for node in nodes if node[0] == "Constant")
        self.assertEqual(data[literal[1]:literal[2]], '"é\u2028"'.encode())
        self.assertEqual(literal[3], '"é\u2028"')
        self.assertEqual(sum(node[0] == "Add" for node in nodes), 2)

    def test_syntax_error_offsets(self):
        data = "\ufeff# header\r\nπ = )".encode("utf-8")
        lines = run("parser.py", data)
        self.assertEqual(lines[0], "SHIBA30-TREE/1")
        record, offset, message = lines[1].split("\t")
        self.assertEqual((record, int(offset)), ("ERROR", data.index(b")")))
        self.assertIn("unmatched", bytes.fromhex(message).decode("utf-8"))
        self.assertEqual(run("parser.py", b"#\xff")[1].split("\t")[:2], ["ERROR", "1"])

    def test_checker_context_errors_without_execution(self):
        data = "π = 0; break\n".encode("utf-8")
        self.tree(data)
        lines = run("checker.py", data)
        self.assertEqual(lines[0], "SHIBA30-CHECK/1")
        record, offset, message = lines[1].split("\t")
        self.assertEqual((record, int(offset)), ("ERROR", data.index(b"break")))
        self.assertIn("outside loop", bytes.fromhex(message).decode("utf-8"))
        self.assertEqual(
            run("checker.py", b"import __nonexistent_module\nraise RuntimeError('no execution')"),
            ["SHIBA30-CHECK/1", "CHECKED"],
        )

    def test_source_encoding_cookies(self):
        for encoding, name, spelling in [
            ("latin-1", "café", '"olé"'),
            ("cp1252", "café", '"€“"'),
            ("shift_jis", "変数", '"日本語"'),
            ("gb18030", "变量", '"🦊"'),
        ]:
            with self.subTest(encoding=encoding):
                header = f"#!/usr/bin/env python\r\n# coding: {encoding}\r"
                data = (header + f"{name} = {spelling}; tail = 1\r\n").encode(encoding)
                self.assertEqual(ast.parse(data).body[0].value.value, spelling[1:-1])
                nodes = self.tree(data)
                target = next(node for node in nodes if node[0] == "Name")
                self.assertEqual(data[target[1]:target[2]], name.encode(encoding))
                literals = [node for node in nodes if node[0] == "Constant"]
                literal, tail = literals
                self.assertEqual(data[literal[1]:literal[2]], spelling.encode(encoding))
                self.assertEqual(literal[3], spelling)
                self.assertEqual(tail[1], data.index(b"1\r\n"))
                self.assertEqual(run("checker.py", data), ["SHIBA30-CHECK/1", "CHECKED"])

    def test_encoded_diagnostics_use_original_bytes(self):
        base = '# coding: shift_jis\n変数="日本語"; '.encode("shift_jis")
        for tool, suffix, message in [
            ("parser.py", b")", "unmatched"),
            ("checker.py", b"break", "outside loop"),
        ]:
            with self.subTest(tool=tool):
                lines = run(tool, base + suffix)
                record, offset, text = lines[1].split("\t")
                self.assertEqual((record, int(offset)), ("ERROR", len(base)))
                self.assertIn(message, bytes.fromhex(text).decode("utf-8"))
        base = b"# coding: cp1252\nx="
        self.assertEqual(run("parser.py", base + b"\x81")[1].split("\t")[:2],
                         ["ERROR", str(len(base))])

    def test_multiline_literal_preserves_noncanonical_source_bytes(self):
        data = b'# coding: cp932\r\nx = """\x87\x90\r\n\xfaJ"""\r\n'
        literal = next(node for node in self.tree(data) if node[0] == "Constant")
        self.assertEqual(data[literal[1]:literal[2]], b'"""\x87\x90\r\n\xfaJ"""')
        self.assertEqual(literal[3], '"""≒\r\nⅠ"""')

    def test_encoding_cookie_scope_and_bom(self):
        self.tree(b'pass\n# coding: shift_jis\nx="\xc3\xa9"')
        self.tree(b'\xef\xbb\xbf# coding: UTF_8\nx="\xc3\xa9"')
        for data, message in [
            (b"\xef\xbb\xbf# coding: latin-1\n", "conflicts"),
            (b"# coding: unknown_example\n", "unknown encoding"),
        ]:
            record, offset, text = run("parser.py", data)[1].split("\t")
            self.assertEqual((record, int(offset)), ("ERROR", data.index(b": ") + 2))
            self.assertIn(message, bytes.fromhex(text).decode("utf-8"))

    def test_rejects_unrepresentable_codec_boundaries(self):
        data = '# coding: iso2022_jp\nx="日本語"\n'.encode("iso2022_jp")
        self.assertEqual(ast.parse(data).body[0].value.value, "日本語")
        record, offset, text = run("parser.py", data)[1].split("\t")
        self.assertEqual((record, int(offset)), ("ERROR", data.index(b"\x1b")))
        self.assertIn("does not give exact byte spans", bytes.fromhex(text).decode("utf-8"))

    def test_empty_module(self):
        self.assertEqual(self.tree(b""), [("Module", 0, 0, "", [])])


if __name__ == "__main__":
    unittest.main()
