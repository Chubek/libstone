import os
from pathlib import Path
import shutil
import subprocess
import sys
import unittest


PROFILE = Path(__file__).resolve().parents[1]


def run(executable, source, **options):
    return subprocess.run(
        [str(PROFILE / executable)],
        input=source,
        stdout=subprocess.PIPE,
        check=True,
        **options,
    ).stdout.splitlines()


class StandardMLProfileTest(unittest.TestCase):
    def parse(self, source):
        magic, *lines = run("parser.sh", source)
        self.assertEqual(magic, b"SHIBA30-TREE/1")
        return lines

    def test_module_and_core_trees(self):
        source = (PROFILE / "example.sml").read_bytes()
        lines = iter(self.parse(source))
        for section in (b"AST", b"CST"):
            self.assertEqual(next(lines), section)
            nodes = []
            seen = set()
            for line in lines:
                marker, *fields = line.split(b"\t")
                if marker == b"R":
                    self.assertEqual(int(fields[0]), len(nodes) - 1)
                    self.assertEqual(nodes[-1], (0, len(source)))
                    break
                self.assertEqual(marker, b"N")
                kind, start, end, text, children = fields
                start, end = int(start), int(end)
                self.assertTrue(0 <= start <= end <= len(source))
                if text != b"-":
                    self.assertEqual(bytes.fromhex(text.decode()), source[start:end])
                if children != b"-":
                    for child in map(int, children.split(b",")):
                        self.assertLess(child, len(nodes))
                        self.assertTrue(start <= nodes[child][0] <= nodes[child][1] <= end)
                nodes.append((start, end))
                seen.add(kind)
            self.assertTrue(
                {b"signature_sigdec", b"functor_fctdec", b"structure_strdec",
                 b"datatype_dec", b"infix_dec", b"let_exp", b"case_exp", b"typed_pat"} <= seen
            )
            self.assertEqual(b"block_comment" in seen, section == b"CST")
            self.assertEqual(b"token" in seen, section == b"CST")
        self.assertIsNone(next(lines, None))

    def test_syntax_errors_after_multibyte_comment(self):
        prefix = "(* café *)\nval bad = ".encode()
        for malformed in (b'"\\q"', b'#"two"', b"(* unterminated", b"(*)"):
            with self.subTest(malformed=malformed):
                (record,) = self.parse(prefix + malformed)
                kind, offset, message = record.split(b"\t")
                self.assertEqual(kind, b"ERROR")
                self.assertEqual(int(offset), len(prefix))
                self.assertIn("Standard ML", bytes.fromhex(message.decode()).decode())

    def test_invalid_utf8_byte_offset(self):
        prefix = "(* café ".encode()
        (record,) = self.parse(prefix + b"\x80 *)")
        self.assertEqual(record.split(b"\t")[:2], [b"ERROR", str(len(prefix)).encode()])

    def test_layered_pattern(self):
        self.assertIn(b"as_pat", b"\n".join(self.parse(b"val xs : int list as x :: _ = [1]")))
        (record,) = self.parse(b"val M.x as y = 1")
        self.assertEqual(record.split(b"\t")[:2], [b"ERROR", b"4"])

    def test_missing_compiler_is_incomplete(self):
        output = subprocess.check_output(
            [sys.executable, str(PROFILE / "checker.py")],
            input=b"val x = 1",
            env={**os.environ, "PATH": ""},
        )
        self.assertEqual(output.splitlines(), [b"SHIBA30-CHECK/1", b"INCOMPLETE"])

    @unittest.skipUnless(shutil.which("mlton"), "MLton is not on PATH")
    def test_compiler_checks_types_without_evaluating(self):
        example = (PROFILE / "example.sml").read_bytes()
        source = example + b'val _ = raise Fail "must not run"\n'
        self.assertEqual(run("checker.py", source), [b"SHIBA30-CHECK/1", b"CHECKED"])

        prefix = "(* café *)\r\n\tval ".encode()
        magic, record = run("checker.py", prefix + b"bad : int = false")
        self.assertEqual(magic, b"SHIBA30-CHECK/1")
        kind, offset, message = record.split(b"\t")
        self.assertEqual(kind, b"ERROR")
        self.assertEqual(int(offset), len(prefix))
        self.assertIn("int", bytes.fromhex(message.decode()).decode())


if __name__ == "__main__":
    unittest.main()
