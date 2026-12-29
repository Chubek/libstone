#!/usr/bin/env python3
"""Henpeck local reproducible projects and stdio Language Server (Python 3.10+)."""
import argparse
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import subprocess
import sys
import tempfile
from urllib.parse import urlparse, unquote

MAX_SOURCE = 16 * 1024 * 1024
MAX_TOTAL = 64 * 1024 * 1024
MAX_MESSAGE = 2 * 1024 * 1024
MAX_OUTPUT = 4 * 1024 * 1024
MAX_MODULES = 256
MAX_CHANGES = 256
MAX_EDIT_SCAN = 32 * 1024 * 1024
LSP_NEWLINE = re.compile(r"\r\n|\r|\n")
NATIVE_NEWLINE = re.compile(r"\r?\n")


class Error(Exception):
    pass


def require(ok, message):
    if not ok:
        raise Error(message)


def strict_pairs(pairs):
    result = {}
    for key, value in pairs:
        require(key not in result, "duplicate JSON key: " + key)
        result[key] = value
    return result


def decode(data):
    return json.loads(data, object_pairs_hook=strict_pairs,
                      parse_constant=lambda x: (_ for _ in ()).throw(Error("invalid JSON number")))


def encode(value):
    return (json.dumps(value, ensure_ascii=False, sort_keys=True, separators=(",", ":"), allow_nan=False) + "\n").encode()


def read(path, limit=MAX_SOURCE):
    with path.open("rb") as f:
        data = f.read(limit + 1)
    require(len(data) <= limit, f"file too large: {path.name}")
    return data


def sha(data):
    return hashlib.sha256(data).hexdigest()


def engine_path(value):
    path = shutil.which(value)
    require(path is not None, "henpeck executable not found")
    return Path(path).resolve(strict=True)


def engine_sha(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def module_path(root, name):
    require(isinstance(name, str) and 0 < len(name) <= 1024 and "\\" not in name and "\x00" not in name,
            "invalid module path")
    pure = PurePosixPath(name)
    require(not pure.is_absolute() and pure.as_posix() == name and pure.suffix == ".hen"
            and all(part not in (".", "..") for part in pure.parts), "module must be a normalized relative .hen file")
    path = root.joinpath(*pure.parts)
    # Reject symlinks, including symlinked parents. Do not follow a packaged
    # manifest outside the selected project or execute an arbitrary entry point.
    cursor = root
    for part in pure.parts:
        cursor = cursor / part
        require(not cursor.is_symlink(), "symlink in module path")
    require(path.is_file() and path.resolve(strict=True).is_relative_to(root), "missing or escaped module")
    return path


def project_layout(manifest):
    raw = read(manifest, MAX_MESSAGE)
    value = decode(raw)
    require(isinstance(value, dict) and set(value) == {"format", "foundation", "modules"},
            "project must contain format, foundation and ordered modules")
    require(value["format"] == "henpeck-project/1" and value["foundation"] in ("HOL", "IHOL"),
            "unsupported project format or foundation")
    names = value["modules"]
    require(isinstance(names, list) and 0 < len(names) <= MAX_MODULES and all(isinstance(n,str) for n in names)
            and len(set(names)) == len(names), "invalid or duplicate project modules")
    root = manifest.parent.resolve(strict=True)
    return value["foundation"], names, root, sha(raw)


def project(layout, overlays=None):
    foundation, names, root, digest = layout
    records, sources, paths, total = [], [], [], 0
    for name in names:
        path = module_path(root, name)
        data = overlays[path] if overlays is not None and path in overlays else read(path)
        require(data is not None, f"project module is out of sync: {name}")
        total += len(data)
        require(len(data) <= MAX_SOURCE and total <= MAX_TOTAL, "project source budget")
        data.decode("utf-8")
        records.append({"path": name, "bytes": len(data), "sha256": sha(data)})
        sources.append(data)
        paths.append(path)
    return foundation, records, sources, paths, digest


def lock_value(manifest, engine):
    foundation, records, sources, paths, digest = project(project_layout(manifest))
    return {"format": "henpeck-lock/1", "foundation": foundation,
            "manifest_sha256": digest, "engine_sha256": engine_sha(engine), "modules": records}, sources, paths


def write_lock(manifest, lock, engine, replace=False):
    value, _, _ = lock_value(manifest, engine)
    data = encode(value)
    if replace:
        # Atomic replacement is only offered by explicit --replace.
        with tempfile.NamedTemporaryFile(dir=lock.parent, delete=False) as f:
            name = Path(f.name)
            try:
                f.write(data); f.flush(); os.fsync(f.fileno())
                os.replace(name, lock)
            finally:
                name.unlink(missing_ok=True)
    else:
        with lock.open("xb") as f:
            f.write(data)
    return value


def invoke(engine, args, timeout):
    def limits():
        import resource
        resource.setrlimit(resource.RLIMIT_FSIZE, (MAX_SOURCE, MAX_SOURCE))
        resource.setrlimit(resource.RLIMIT_CPU, (max(1, int(timeout)), max(1, int(timeout)) + 1))
    with tempfile.TemporaryFile() as output, tempfile.TemporaryFile() as errors:
        try:
            r = subprocess.run([str(engine), *args], stdin=subprocess.DEVNULL,
                               stdout=output, stderr=errors, timeout=timeout, check=False,
                               preexec_fn=limits if os.name == "posix" else None)
        except subprocess.TimeoutExpired as exc:
            raise Error("Henpeck check timed out") from exc
        output.seek(0); errors.seek(0)
        out, err = output.read(MAX_OUTPUT+1), errors.read(MAX_OUTPUT+1)
        require(len(out)<=MAX_OUTPUT and len(err)<=MAX_OUTPUT, "Henpeck output exceeded limit")
        return r.returncode, out.decode("utf-8","replace"), err.decode("utf-8","replace")


def snapshot(temp, sources, suffix=".hen"):
    paths=[]
    for i, data in enumerate(sources):
        p=temp/f"{i:04d}{suffix}"
        p.write_bytes(data); paths.append(p)
    return paths


def run_sources(engine, foundation, sources, temp, output=None, timeout=30, suffix=".hen"):
    staged=snapshot(temp,sources,suffix)
    args=["dependent"] if suffix==".hdt" else ["check"]
    if suffix==".hen" and foundation=="IHOL": args.append("--intuitionistic")
    if output is not None: args.extend(("--out",str(output)))
    args.extend(map(str,staged))
    result=invoke(engine,args,timeout)
    return (*result,staged)


def build(manifest, lock, engine, output, timeout=30):
    expected, sources, paths=lock_value(manifest,engine)
    actual=decode(read(lock,MAX_MESSAGE))
    # Compare JSON values without Python's bool/int/float coercion.
    require(encode(actual)==encode(expected), "project lock mismatch (manifest, ordered source bytes or engine changed)")
    require(not output.exists() and not output.is_symlink(), "output directory already exists")
    with tempfile.TemporaryDirectory(prefix=".henpeck-build-",dir=output.parent) as temp:
        temp=Path(temp); out=temp/"checked"
        code, stdout, stderr, staged=run_sources(engine,expected["foundation"],sources,temp,out,timeout)
        for src, dst in zip(staged,paths): stderr=stderr.replace(str(src),str(dst))
        require(code==0,stderr.strip() or "Henpeck rejected locked project")
        require(engine_sha(engine)==expected["engine_sha256"],"engine changed during build")
        require(not output.exists() and not output.is_symlink(),"output directory already exists")
        out.rename(output)
        return stdout


def uri_path(uri):
    require(isinstance(uri,str),"invalid document URI")
    value=urlparse(uri)
    require(value.scheme=="file" and value.netloc in ("","localhost") and not value.query and not value.fragment,"only local file URIs supported")
    name=unquote(value.path,errors="strict")
    require("\x00" not in name and Path(name).is_absolute(),"invalid absolute document URI")
    return Path(name).resolve()


def utf16_length(text):
    return len(text.encode("utf-16-le")) // 2


def line_bounds(text, line, newline):
    start = 0
    for ending in newline.finditer(text):
        if line == 0:
            return start, ending.start()
        start = ending.end()
        line -= 1
    require(line == 0, "edit line is outside the document")
    return start, len(text)


def edit_position(position):
    require(isinstance(position, dict), "invalid edit position")
    line, character = position.get("line"), position.get("character")
    require(all(type(value) is int and 0 <= value < 2**31 for value in (line, character)),
            "invalid edit position")
    return line, character


def edit_offset(text, line, character):
    start, end = line_bounds(text, line, LSP_NEWLINE)
    for offset in range(start, end):
        if character == 0:
            return offset
        character -= 2 if ord(text[offset]) > 0xFFFF else 1
        require(character >= 0, "edit position splits a UTF-16 surrogate pair")
    # LSP clamps a character beyond the line to the end of that line.
    return end


def apply_changes(text, size, changes):
    require(isinstance(changes, list) and 0 < len(changes) <= MAX_CHANGES,
            "invalid number of document changes")
    scanned = 0
    for change in changes:
        require(isinstance(change, dict) and isinstance(change.get("text"), str)
                and change.keys() <= {"text", "range", "rangeLength"}, "invalid document change")
        replacement = change["text"]
        added = len(replacement.encode())
        require(added <= MAX_MESSAGE, "document size limit")
        if "range" not in change:
            require("rangeLength" not in change, "rangeLength requires an edit range")
            text, size = replacement, added
        else:
            require(text is not None, "document is out of sync; full text required")
            scanned += size
            require(scanned <= MAX_EDIT_SCAN, "document edit scan limit")
            span = change["range"]
            require(isinstance(span, dict), "invalid edit range")
            first = edit_position(span.get("start"))
            last = edit_position(span.get("end"))
            require(first <= last, "reversed edit range")
            start = edit_offset(text, *first)
            end = edit_offset(text, *last)
            removed = text[start:end]
            if "rangeLength" in change:
                length = change["rangeLength"]
                require(type(length) is int and length == utf16_length(removed),
                        "rangeLength does not match the UTF-16 edit span")
            size += added - len(removed.encode())
            require(size <= MAX_MESSAGE, "document size limit")
            text = text[:start] + replacement + text[end:]
    return text, size


def diagnostic_at(text,line,column,message,severity=1):
    # The native lexer counts UTF-8 bytes and only LF advances its line.
    native_line = min(max(0, line-1), text.count("\n"))
    start, end = line_bounds(text, native_line, NATIVE_NEWLINE)
    prefix = text[start:end].encode()[:max(0, column-1)].decode("utf-8", "ignore")
    offset = start + len(prefix)
    line, start = 0, 0
    for ending in LSP_NEWLINE.finditer(text, 0, offset):
        line += 1
        start = ending.end()
    character = utf16_length(text[start:offset])
    width = utf16_length(text[offset]) if offset < len(text) and text[offset] not in "\r\n" else 0
    return {"range":{"start":{"line":line,"character":character},"end":{"line":line,"character":character+width}},
            "severity":severity,"source":"henpeck","message":message[:4096]}


@dataclass(frozen=True)
class Document:
    uri: str
    version: int
    text: str | None  # A rejected revision is open but has no synchronized text.
    size: int


class Server:
    def __init__(self,engine,stdin,stdout,timeout=15):
        self.engine,self.stdin,self.stdout,self.timeout=engine,stdin,stdout,timeout
        self.docs={};self.root=None;self.initialized=False;self.shutdown=False

    def send(self,value):
        payload=encode({"jsonrpc":"2.0",**value})
        require(len(payload)<=MAX_MESSAGE,"LSP output limit")
        self.stdout.write(f"Content-Length: {len(payload)}\r\n\r\n".encode()+payload)
        self.stdout.flush()

    def read_message(self):
        headers={}
        while True:
            line=self.stdin.readline(4097)
            if not line and not headers: return None
            require(line and len(line)<=4096 and line.endswith(b"\r\n"),"malformed LSP headers")
            if line==b"\r\n": break
            key,sep,value=line[:-2].partition(b":")
            key=key.lower()
            require(sep and key not in headers and len(headers)<16,"malformed LSP header")
            headers[key]=value.strip()
        size=headers.get(b"content-length",b"")
        require(size.isdigit() and len(size)<=8 and int(size)<=MAX_MESSAGE,"invalid LSP message length")
        n=int(size);data=self.stdin.read(n);require(len(data)==n,"truncated LSP message")
        result=decode(data);require(isinstance(result,dict) and result.get("jsonrpc")=="2.0","invalid JSON-RPC request")
        return result

    def publish(self,uri,version,diagnostics):
        p={"uri":uri,"diagnostics":diagnostics}
        if version is not None:p["version"]=version
        self.send({"method":"textDocument/publishDiagnostics","params":p})

    def workspace(self):
        manifest = self.root / "henpeck.json" if self.root is not None else None
        if manifest is not None and manifest.is_file():
            return project_layout(manifest)
        return None

    @staticmethod
    def project_contains(layout, path):
        _, names, root, _ = layout
        return path.is_relative_to(root) and path.relative_to(root).as_posix() in names

    def check(self,path,layout=None):
        text = self.docs[path].text
        affected = [path]
        try:
            suffix=path.suffix
            require(suffix in (".hen",".hdt"),"unsupported document type")
            paths,sources,foundation=[path],[text.encode()],"HOL"
            if suffix==".hen":
                if layout is None:
                    layout = self.workspace()
                if layout is not None and self.project_contains(layout, path):
                    affected = [real for real in self.docs if self.project_contains(layout, real)]
                    overlays = {}
                    for real in affected:
                        source = self.docs[real].text
                        overlays[real] = source.encode() if source is not None else None
                    foundation,_,sources,paths,_=project(layout,overlays)
                else:
                    clean=re.sub(r"/\*.*?\*/|//[^\n]*","",text,flags=re.S)
                    if re.match(r"\s*theory\s+[\w.]+\s*:\s*IHOL\b",clean):foundation="IHOL"
            with tempfile.TemporaryDirectory(prefix="henpeck-lsp-") as temp:
                code,_,err,staged=run_sources(self.engine,foundation,sources,Path(temp),timeout=self.timeout,suffix=suffix)
            by_path={}
            if code:
                for source,real,data in zip(staged,paths,sources):
                    match=re.search(re.escape(str(source))+r":(\d+):(\d+):\s*([^\n]*)",err)
                    if match:
                        by_path[real]=[diagnostic_at(data.decode(),int(match[1]),int(match[2]),match[3])]
                        break
                if suffix==".hdt" and not by_path:
                    match=re.search(r"henpeck: (\d+):(\d+):\s*([^\n]*)",err)
                    if match:by_path[path]=[diagnostic_at(text,int(match[1]),int(match[2]),match[3])]
                if not by_path:
                    by_path[path]=[diagnostic_at(text,1,1,err.strip() or "Henpeck check failed")]
            for real in affected:
                current = self.docs[real]
                diags = by_path.get(real, [])
                if code and not diags:
                    diags = [diagnostic_at(current.text, 1, 1, "Project check blocked by an error in another module", 2)]
                self.publish(current.uri, current.version, diags)
        except (Error,OSError,UnicodeError,ValueError,RecursionError) as exc:
            for real in affected:
                current = self.docs[real]
                if current.text is not None:
                    self.publish(current.uri, current.version, [diagnostic_at(current.text, 1, 1, str(exc))])

    def recheck_project(self, path):
        if path.suffix != ".hen":
            return
        layout = self.workspace()
        if layout is not None and self.project_contains(layout, path):
            for other, current in self.docs.items():
                if current.text is not None and self.project_contains(layout, other):
                    self.check(other, layout)
                    break

    def update_document(self, method, params):
        document = params["textDocument"]
        uri = document["uri"]
        path = uri_path(uri)
        old = self.docs.get(path)
        if method == "textDocument/didClose":
            if old is not None and old.uri == uri:
                del self.docs[path]
                self.publish(uri, None, [])
                self.recheck_project(path)
            return

        version = document["version"]
        require(type(version) is int and -2**31 <= version < 2**31, "invalid document version")
        if method == "textDocument/didOpen":
            if old is not None:
                return
            require(len(self.docs) < MAX_MODULES, "open document limit")
            changes = [{"text": document["text"]}]
            text, size = None, 0
        else:
            require(old is not None and old.uri == uri, "change to unopened document")
            if version <= old.version:
                return
            changes = params.get("contentChanges")
            text, size = old.text, old.size

        try:
            text, size = apply_changes(text, size, changes)
            require(sum(doc.size for real, doc in self.docs.items() if real != path) + size <= MAX_TOTAL,
                    "open document byte limit")
        except (Error, UnicodeError) as exc:
            # A newer rejected batch may have changed the client's text. Do
            # not interpret subsequent ranges against the previous snapshot.
            if old is not None:
                self.docs[path] = Document(uri, version, None, 0)
                self.publish(uri, version, [diagnostic_at("", 1, 1, str(exc))])
                self.recheck_project(path)
            raise
        self.docs[path] = Document(uri, version, text, size)
        self.check(path)

    def handle(self,request):
        method=request.get("method");p=request.get("params",{});has_id="id" in request;rid=request.get("id")
        def respond(result=None,error=None):
            if has_id:self.send({"id":rid,"error":error} if error else {"id":rid,"result":result})
        try:
            require(isinstance(p,dict),"invalid request parameters")
            if method=="initialize":
                require(has_id and not self.initialized,"duplicate initialize")
                if p.get("rootUri"):self.root=uri_path(p["rootUri"])
                self.initialized=True
                respond({"capabilities":{"textDocumentSync":{"openClose":True,"change":2},"positionEncoding":"utf-16"},
                         "serverInfo":{"name":"Henpeck","version":"0.2.0"}});return
            if method=="shutdown":
                require(has_id and self.initialized and not self.shutdown,"invalid shutdown")
                self.shutdown=True;respond();return
            if method=="exit":return 0 if self.shutdown else 1
            require(self.initialized and not self.shutdown,"server not active")
            if method in ("initialized","$/cancelRequest","textDocument/didSave"):return
            if method in ("textDocument/didOpen","textDocument/didChange","textDocument/didClose"):
                self.update_document(method,p);return
            respond(error={"code":-32601,"message":"method not supported"})
        except (Error,KeyError,TypeError,ValueError,UnicodeError,OSError,RecursionError) as exc:
            respond(error={"code":-32602,"message":str(exc)[:1024]})

    def run(self):
        while True:
            try:message=self.read_message()
            except (Error,ValueError,UnicodeError,RecursionError) as exc:
                self.send({"id":None,"error":{"code":-32700,"message":str(exc)[:1024]}});return 1
            if message is None:return 0 if self.shutdown else 1
            outcome=self.handle(message)
            if outcome is not None:return outcome


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--engine",default="henpeck")
    parser.add_argument("--timeout",type=int,default=30)
    sub=parser.add_subparsers(dest="command",required=True)
    for name in ("lock","build"):
        cmd=sub.add_parser(name)
        cmd.add_argument("--manifest",type=Path,default=Path("henpeck.json"))
        cmd.add_argument("--lock",type=Path,default=Path("henpeck.lock"))
        if name=="lock":cmd.add_argument("--replace",action="store_true")
        else:cmd.add_argument("--out",type=Path,required=True)
    sub.add_parser("lsp")
    args=parser.parse_args()
    try:
        require(1<=args.timeout<=120,"invalid timeout")
        engine=engine_path(args.engine)
        if args.command=="lock":
            value=write_lock(args.manifest,args.lock,engine,args.replace)
            print(f"locked {len(value['modules'])} modules")
        elif args.command=="build":print(build(args.manifest,args.lock,engine,args.out,args.timeout),end="")
        else:return Server(engine,sys.stdin.buffer,sys.stdout.buffer,args.timeout).run()
        return 0
    except (Error,OSError,ValueError,UnicodeError,RecursionError) as exc:
        print(f"henpeck-tool: {exc}",file=sys.stderr);return 1


if __name__=="__main__":
    sys.exit(main())
