from contextlib import contextmanager
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

TOOL=Path(sys.argv[1]).resolve();ENGINE=Path(sys.argv[2]).resolve()
sys.argv=sys.argv[:1]
sys.path.insert(0,str(TOOL.parent))
import henpeck_tool as tool


def edit(start, end, text, **fields):
    return {"range": {"start": {"line": start[0], "character": start[1]},
                      "end": {"line": end[0], "character": end[1]}},
            "text": text, **fields}


class Tooling(unittest.TestCase):
    def test_project(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);a=root/"a.hen";b=root/"b.hen"
            a.write_text("theory A : IHOL { theorem t : true proof { auto; } }")
            b.write_text("theory B : IHOL { import A; theorem u : true proof { exact t; } }")
            manifest=root/"henpeck.json";lock=root/"henpeck.lock"
            manifest.write_bytes(tool.encode({"format":"henpeck-project/1","foundation":"IHOL","modules":["a.hen","b.hen"]}))
            tool.write_lock(manifest,lock,ENGINE)
            original=lock.read_bytes()
            tool.write_lock(manifest,lock,ENGINE,True)
            self.assertEqual(original,lock.read_bytes())
            text=tool.build(manifest,lock,ENGINE,root/"out")
            self.assertIn("checked 2 theorem(s), 2 module(s)",text)
            for theorem in ("t","u"):
                done=subprocess.run([ENGINE,"replay","--no-classical",root/"out"/(theorem+".fst"),root/"out"/(theorem+".fsp")],capture_output=True)
                self.assertEqual(done.returncode,0,done.stderr)
            # Deterministic output under explicit fresh snapshot.
            tool.build(manifest,lock,ENGINE,root/"out2")
            self.assertEqual({x.name:x.read_bytes() for x in (root/"out").iterdir()},
                             {x.name:x.read_bytes() for x in (root/"out2").iterdir()})
            equivalent = json.loads(original)
            equivalent["modules"][0]["bytes"] = float(equivalent["modules"][0]["bytes"])
            lock.write_bytes(tool.encode(equivalent))
            with self.assertRaisesRegex(tool.Error, "lock mismatch"):
                tool.build(manifest, lock, ENGINE, root/"bad")
            self.assertFalse((root/"bad").exists())
            lock.write_bytes(original)
            b.write_text(b.read_text()+"\n")
            with self.assertRaisesRegex(tool.Error,"lock mismatch"):tool.build(manifest,lock,ENGINE,root/"bad")
            self.assertFalse((root/"bad").exists())
            manifest.write_bytes(tool.encode({"format":"henpeck-project/1","foundation":"IHOL","modules":["../a.hen"]}))
            with self.assertRaises(tool.Error):tool.write_lock(manifest,root/"other.lock",ENGINE)
            if hasattr(Path,"symlink_to"):
                (root/"link.hen").symlink_to(a)
                manifest.write_bytes(tool.encode({"format":"henpeck-project/1","foundation":"IHOL","modules":["link.hen"]}))
                with self.assertRaises(tool.Error):tool.write_lock(manifest,root/"other.lock",ENGINE)

    def test_edit_ranges_and_limits(self):
        source = "🧪\r\né\rx\n"
        size = len(source.encode())
        self.assertEqual(tool.apply_changes(source, size, [
            edit((0, 0), (1, 1), "λ", rangeLength=5),
            edit((1, 99), (2, 0), "!"),
        ]), ("λ\rx!", len("λ\rx!".encode())))
        for change, reason in [
            (edit((0, 1), (0, 2), ""), "surrogate pair"),
            (edit((0, 2), (0, 0), ""), "reversed"),
            (edit((4, 0), (4, 0), ""), "outside"),
            (edit((True, 0), (1, 0), ""), "invalid edit position"),
            (edit((0, -1), (0, 0), ""), "invalid edit position"),
            (edit((0, 0), (1, 0), "", rangeLength=3), "rangeLength"),
        ]:
            with self.subTest(change=change), self.assertRaisesRegex(tool.Error, reason):
                tool.apply_changes(source, size, [change])

        with mock.patch.object(tool, "MAX_MESSAGE", 5):
            with self.assertRaisesRegex(tool.Error, "document size limit"):
                tool.apply_changes("é", 2, [edit((0, 1), (0, 1), "🧪"), {"text": ""}])
        with mock.patch.object(tool, "MAX_EDIT_SCAN", 5):
            with self.assertRaisesRegex(tool.Error, "scan limit"):
                tool.apply_changes("abc", 3, [edit((0, 0), (0, 0), "")] * 2)
        with self.assertRaisesRegex(tool.Error, "number of document changes"):
            tool.apply_changes("", 0, [{"text": ""}] * (tool.MAX_CHANGES + 1))

    @contextmanager
    def lsp(self, root):
        proc = subprocess.Popen([sys.executable, TOOL, "--engine", ENGINE, "lsp"],
                                stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)

        def send(method, params, id=None):
            data = json.dumps({"jsonrpc": "2.0", "method": method, "params": params,
                               **({"id": id} if id is not None else {})}).encode()
            proc.stdin.write(f"Content-Length: {len(data)}\r\n\r\n".encode() + data)
            proc.stdin.flush()

        def recv():
            header = proc.stdout.readline()
            self.assertTrue(header.startswith(b"Content-Length:"), header)
            size = int(header.split(b":")[1])
            self.assertEqual(proc.stdout.readline(), b"\r\n")
            return json.loads(proc.stdout.read(size))

        def diagnostics(uri, version):
            msg = recv()
            self.assertEqual(msg["method"], "textDocument/publishDiagnostics")
            params = msg["params"]
            self.assertEqual(params["uri"], uri)
            if version is None:
                self.assertNotIn("version", params)
            else:
                self.assertEqual(params["version"], version)
            return params["diagnostics"]

        try:
            send("initialize", {"rootUri": root.as_uri()}, 1)
            capabilities = recv()["result"]["capabilities"]
            self.assertEqual(capabilities["positionEncoding"], "utf-16")
            self.assertEqual(capabilities["textDocumentSync"], {"openClose": True, "change": 2})
            yield send, diagnostics
            send("shutdown", {}, 2)
            self.assertIsNone(recv()["result"])
            send("exit", {})
            self.assertEqual(proc.wait(timeout=5), 0)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
            for f in (proc.stdin, proc.stdout, proc.stderr):
                f.close()

    def test_lsp_incremental(self):
        with tempfile.TemporaryDirectory() as tmp, self.lsp(Path(tmp)) as (send, diagnostics):
            uri = (Path(tmp)/"file.hen").as_uri()
            valid = "theory A:IHOL { /* 🧪 */ theorem t : true proof { auto; } }\r\n"

            def open_doc(version, text, address=uri):
                send("textDocument/didOpen", {"textDocument": {"uri": address, "version": version, "text": text}})

            def change(version, *changes):
                send("textDocument/didChange", {"textDocument": {"uri": uri, "version": version},
                                                "contentChanges": list(changes)})

            open_doc(1, valid)
            self.assertEqual(diagnostics(uri, 1), [])
            open_doc(99, "bad")
            open_doc(98, "bad", uri.replace("file.hen", "%66ile.hen"))

            # The second edit indexes the shortened document, and the final
            # edit spans the CRLF at its new position.
            change(4, edit((0, 19), (0, 21), ""),
                   edit((0, 23), (0, 55), "nope;"),
                   edit((0, 999), (1, 0), "\r", rangeLength=2))
            self.assertEqual(diagnostics(uri, 4)[0]["range"]["start"], {"line": 0, "character": 23})

            # Full-text fallback and native diagnostics with a bare CR and
            # an astral prefix. The stale version must not run a check.
            change(3, {"text": "bad"})
            change(5, {"text": "theory A:IHOL {\r/* 🧪 */ nope; }"})
            self.assertEqual(diagnostics(uri, 5)[0]["range"]["start"], {"line": 1, "character": 9})

            change(6, edit((1, 9), (1, 13), "bad"),
                   edit((1, 4), (1, 6), ""))
            self.assertIn("surrogate pair", diagnostics(uri, 6)[0]["message"])
            change(6, {"text": valid})  # A duplicate cannot reestablish synchronization.
            change(7, edit((0, 0), (0, 0), " "))
            self.assertIn("full text required", diagnostics(uri, 7)[0]["message"])
            change(9, {"text": valid}, edit((0, 19), (0, 21), "🦉"))
            self.assertEqual(diagnostics(uri, 9), [])

            send("textDocument/didClose", {"textDocument": {"uri": uri}})
            self.assertEqual(diagnostics(uri, None), [])
            open_doc(1, valid)
            self.assertEqual(diagnostics(uri, 1), [])

    def test_lsp_dependent(self):
        with tempfile.TemporaryDirectory() as tmp, self.lsp(Path(tmp)) as (send, diagnostics):
            uri = (Path(tmp)/"identity.hdt").as_uri()
            source = "theory D : DTT {\r\n  theorem id : pi(n:Nat,Nat) = lam(n:Nat,n);\r\n}"
            send("textDocument/didOpen", {"textDocument": {"uri": uri, "version": 1, "text": source}})
            self.assertEqual(diagnostics(uri, 1), [])
            send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 2},
                                            "contentChanges": [edit((1, 2), (1, 9), "bogus")]})
            self.assertEqual(diagnostics(uri, 2)[0]["range"]["start"], {"line": 1, "character": 2})

    def test_lsp_project_overlays(self):
        with tempfile.TemporaryDirectory() as tmp, self.lsp(Path(tmp)) as (send, diagnostics):
            root = Path(tmp)
            a, b = root/"a.hen", root/"b.hen"
            a_text = "theory A : IHOL { theorem t : true proof { auto; } }"
            b_text = "theory B : IHOL { import A; theorem u : true proof { exact t; } }"
            a.write_text(a_text)
            b.write_text(b_text)
            a_uri, b_uri = a.as_uri(), b.as_uri()
            manifest = root/"henpeck.json"
            manifest.write_bytes(tool.encode({"format": "henpeck-project/1", "foundation": "HOL",
                                              "modules": ["a.hen"]}))
            send("textDocument/didOpen", {"textDocument": {"uri": a_uri, "version": 1, "text": a_text}})
            self.assertIn("IHOL source requires intuitionistic session", diagnostics(a_uri, 1)[0]["message"])

            manifest.write_bytes(tool.encode({"format": "henpeck-project/1", "foundation": "IHOL",
                                              "modules": ["a.hen", "b.hen"]}))
            send("textDocument/didOpen", {"textDocument": {"uri": b_uri, "version": 1, "text": b_text}})
            self.assertEqual(diagnostics(a_uri, 1), [])
            self.assertEqual(diagnostics(b_uri, 1), [])

            send("textDocument/didChange", {"textDocument": {"uri": a_uri, "version": 2},
                                            "contentChanges": [{"text": "theory A : IHOL { nope; }"}]})
            self.assertTrue(diagnostics(a_uri, 2))
            self.assertIn("blocked", diagnostics(b_uri, 1)[0]["message"])

            send("textDocument/didChange", {"textDocument": {"uri": a_uri, "version": 3},
                                            "contentChanges": [edit((9, 0), (9, 0), " ")]})
            self.assertIn("outside", diagnostics(a_uri, 3)[0]["message"])
            self.assertIn("a.hen", diagnostics(b_uri, 1)[0]["message"])

            send("textDocument/didClose", {"textDocument": {"uri": a_uri}})
            self.assertEqual(diagnostics(a_uri, None), [])
            self.assertEqual(diagnostics(b_uri, 1), [])

if __name__=="__main__":unittest.main()
