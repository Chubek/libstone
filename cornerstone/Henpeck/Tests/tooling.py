import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

TOOL=Path(sys.argv[1]).resolve();ENGINE=Path(sys.argv[2]).resolve()
sys.argv=sys.argv[:1]
sys.path.insert(0,str(TOOL.parent))
import henpeck_tool as tool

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
            b.write_text(b.read_text()+"\n")
            with self.assertRaisesRegex(tool.Error,"lock mismatch"):tool.build(manifest,lock,ENGINE,root/"bad")
            self.assertFalse((root/"bad").exists())
            manifest.write_bytes(tool.encode({"format":"henpeck-project/1","foundation":"IHOL","modules":["../a.hen"]}))
            with self.assertRaises(tool.Error):tool.write_lock(manifest,root/"other.lock",ENGINE)
            if hasattr(Path,"symlink_to"):
                (root/"link.hen").symlink_to(a)
                manifest.write_bytes(tool.encode({"format":"henpeck-project/1","foundation":"IHOL","modules":["link.hen"]}))
                with self.assertRaises(tool.Error):tool.write_lock(manifest,root/"other.lock",ENGINE)

    def test_lsp(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);uri=(root/"file.hen").as_uri()
            proc=subprocess.Popen([sys.executable,TOOL,"--engine",ENGINE,"lsp"],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
            def send(method,params,id=None):
                data=json.dumps({"jsonrpc":"2.0","method":method,"params":params,**({"id":id} if id is not None else {})}).encode()
                proc.stdin.write(f"Content-Length: {len(data)}\r\n\r\n".encode()+data);proc.stdin.flush()
            def recv():
                header=proc.stdout.readline()
                self.assertTrue(header.startswith(b"Content-Length:"),header)
                size=int(header.split(b":")[1])
                self.assertEqual(proc.stdout.readline(),b"\r\n")
                return json.loads(proc.stdout.read(size))
            try:
                send("initialize",{"rootUri":root.as_uri()},1)
                self.assertEqual(recv()["result"]["capabilities"]["positionEncoding"],"utf-16")
                send("textDocument/didOpen",{"textDocument":{"uri":uri,"version":1,"text":"theory A:IHOL { theorem t : true proof { auto; } }"}})
                self.assertEqual(recv()["params"]["diagnostics"],[])
                send("textDocument/didChange",{"textDocument":{"uri":uri,"version":2},"contentChanges":[{"text":"theory A:IHOL { /* 🧪 */ nope; }"}]})
                msg=recv()["params"]
                self.assertEqual(msg["version"],2)
                self.assertEqual(msg["diagnostics"][0]["range"]["start"]["character"],25)
                send("textDocument/didChange",{"textDocument":{"uri":uri,"version":1},"contentChanges":[{"text":"bad"}]})
                send("textDocument/didChange",{"textDocument":{"uri":uri,"version":3},"contentChanges":[{"text":"theory A:HOL {}"}]})
                msg=recv()["params"];self.assertEqual(msg["version"],3);self.assertEqual(msg["diagnostics"],[])
                send("textDocument/didClose",{"textDocument":{"uri":uri}})
                self.assertEqual(recv()["params"]["diagnostics"],[])
                send("shutdown",{},4);self.assertIsNone(recv()["result"])
                send("exit",{})
                self.assertEqual(proc.wait(timeout=5),0)
            finally:
                if proc.poll() is None:proc.kill();proc.wait()
                for f in (proc.stdin,proc.stdout,proc.stderr):f.close()

if __name__=="__main__":unittest.main()
