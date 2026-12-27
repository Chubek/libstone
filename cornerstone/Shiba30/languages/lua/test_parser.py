import pathlib
import subprocess
import unittest


HERE = pathlib.Path(__file__).resolve().parent


class LuaProfileTest(unittest.TestCase):
    def run_provider(self, source, executable="parser.py", protocol=b"SHIBA30-TREE/1"):
        response = subprocess.run(
            [HERE / executable], input=source, capture_output=True, check=True, timeout=10,
        )
        self.assertEqual(response.stderr, b"")
        magic, *records = response.stdout.splitlines()
        self.assertEqual(magic, protocol)
        return records

    def tree(self, source):
        section, *records, root_record = self.run_provider(source)
        self.assertEqual(section, b"AST")
        self.assertEqual(root_record, b"R\t%d" % (len(records) - 1))
        nodes = []
        seen_children = []
        for record in records:
            tag, kind, start, end, text, children = record.split(b"\t")
            self.assertEqual(tag, b"N")
            start, end = int(start), int(end)
            self.assertLessEqual(0, start)
            self.assertLessEqual(start, end)
            self.assertLessEqual(end, len(source))
            text = b"" if text == b"-" else bytes.fromhex(text.decode("ascii"))
            text.decode("utf-8")
            self.assertNotIn(b"\0", text)
            ids = [] if children == b"-" else [int(child) for child in children.split(b",")]
            for child in ids:
                self.assertIn(child, range(len(nodes)))
                self.assertLessEqual(start, nodes[child][1])
                self.assertLessEqual(nodes[child][2], end)
            seen_children.extend(ids)
            nodes.append((kind, start, end, text, ids))
        self.assertEqual(sorted(seen_children), list(range(len(nodes) - 1)))
        self.assertEqual(nodes[-1][:3], (b"chunk", 0, len(source)))
        return nodes

    def error(self, source, **provider):
        record, = self.run_provider(source, **provider)
        tag, offset, message = record.split(b"\t")
        self.assertEqual(tag, b"ERROR")
        return int(offset), bytes.fromhex(message.decode("ascii")).decode("utf-8")

    def test_example_tree_preserves_nested_expression_and_loop(self):
        nodes = self.tree((HERE / "example.lua").read_bytes())
        self.assertIn(b"for_statement", [node[0] for node in nodes])
        self.assertIn(b"attribute", [node[0] for node in nodes])
        addition = next(
            node for node in nodes
            if node[0] == b"binary_expression" and any(nodes[i][3] == b"+" for i in node[4])
        )
        self.assertEqual([nodes[i][0] for i in addition[4]], [
            b"parenthesized_expression", b"token", b"number",
        ])

    def test_does_not_execute_the_chunk(self):
        self.tree(b'error("do not call this"); os.exit(42); return 1')

    def test_lua_rejects_jumps_into_local_scope(self):
        source = b"goto target\nlocal x\n::target::\nreturn x"
        _, message = self.error(source)
        self.assertIn("jumps into the scope of local", message)

    def test_lua_rejects_binary_chunks(self):
        offset, message = self.error(b"\x1bLua\x54")
        self.assertEqual(offset, 0)
        self.assertIn("binary chunk", message)

    def test_error_byte_offset_after_utf8_and_crlf(self):
        prefix = "-- naïve\r\n".encode("utf-8")
        offset, message = self.error(prefix + b"local x = )")
        self.assertEqual(offset, len(prefix))
        self.assertIn("near ')'", message)

    def test_unexpected_eof_and_empty_chunk(self):
        source = b"local function f(\n"
        offset, message = self.error(source)
        self.assertEqual(offset, len(source))
        self.assertIn("near <eof>", message)
        self.assertEqual(len(self.tree(b"")), 1)

    def test_file_headers_and_non_utf8_string(self):
        prefix = b"\xef\xbb\xbf#!/usr/bin/env lua\r\n"
        nodes = self.tree(prefix + b'return "\xff\\z  item"\n')
        self.assertEqual(nodes[0][1], len(prefix))
        self.assertIn(rb"\xff\z  item", [node[3] for node in nodes])

    def test_checker_accepts_compilable_chunk_without_executing_it(self):
        records = self.run_provider(
            b'error("do not call this"); os.exit(42); return missing_global',
            executable="checker.py", protocol=b"SHIBA30-CHECK/1",
        )
        self.assertEqual(records, [b"CHECKED"])

    def test_checker_reports_illegal_vararg_with_byte_offset(self):
        prefix = "-- naïve\r\n".encode("utf-8")
        offset, message = self.error(
            prefix + b"local function f() return ... end",
            executable="checker.py", protocol=b"SHIBA30-CHECK/1",
        )
        self.assertEqual(offset, len(prefix))
        self.assertIn("cannot use '...' outside a vararg function", message)


if __name__ == "__main__":
    unittest.main()
