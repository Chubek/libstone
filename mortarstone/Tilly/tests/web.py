"""Exercise Tilly's directly bound HTTP listener and detached mode."""
import contextlib
import http.client
from pathlib import Path
import os
import signal
import socket
import subprocess
import sys
import tempfile
import time

tilly = Path(sys.argv[1]).resolve()
source = Path(sys.argv[2]).resolve()
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    with socket.socket() as reservation:
        reservation.bind(("127.0.0.1", 0))
        port = reservation.getsockname()[1]
    website = root / "website"
    website.mkdir()
    (website / "index.html").write_text("<h1>Tilly test</h1>")
    (website / "site.css").write_text("body {}")
    (website / "secret.txt").symlink_to(root / "private.txt")
    (root / "private.txt").write_text("outside static root")
    program = root / "test.tly"
    program.write_text((source / "examples/Website.tly").read_text()
                       .replace("port: 8080", f"port: {port}")
                       .replace("examples/website", str(website)))
    log = root / "web.log"
    command = [str(tilly), "daemon", str(program), str(log)]
    subprocess.run([str(tilly), "check", str(program)], check=True, timeout=5)
    result = subprocess.run(command, capture_output=True, text=True, check=True, timeout=5)
    pid = int(result.stdout)

    def request(method, path, body=None):
        with contextlib.closing(http.client.HTTPConnection("127.0.0.1", port, timeout=5)) as conn:
            conn.request(method, path, body)
            response = conn.getresponse()
            return response.status, dict(response.getheaders()), response.read()

    try:
        index = request("GET", "/")
        assert index[0] == 200 and index[2] == b"<h1>Tilly test</h1>", index
        css = request("GET", "/site.css")
        assert css[1]["Content-Type"].startswith("text/css"), css
        head = request("HEAD", "/")
        assert head[0] == 200 and head[1]["Content-Length"] == str(len(index[2])) and head[2] == b"", head
        assert request("GET", "/missing")[0] == 404
        assert request("GET", "/%2e%2e/private.txt")[0] == 403
        assert request("GET", "/secret.txt")[0] == 403
        echo = request("POST", "/api/echo", b'hello"\n')
        assert echo[0] == 200 and echo[2] == b'"hello\\"\\u000a"', (echo, log.read_text())
        target = request("GET", "/inspect?a=1&b=2")
        assert target[0] == 200 and target[2] == b"/inspect?a=1&amp;b=2", target
        assert request("GET", "/health")[2] == b"ok"
        with socket.create_connection(("127.0.0.1", port), timeout=5) as conn:
            conn.sendall(b"GET / HTTP/1.1\r\n\r\n")
            assert conn.recv(4096).startswith(b"HTTP/1.1 400")
        conflict = subprocess.run(command, capture_output=True, text=True, timeout=5)
        assert conflict.returncode != 0 and not conflict.stdout and "bind HTTP" in conflict.stderr, conflict
    finally:
        os.kill(pid, signal.SIGTERM)
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            try:
                with socket.create_connection(("127.0.0.1", port), timeout=0.25):
                    time.sleep(0.05)
            except OSError:
                break
        else:
            raise AssertionError("listener still accepts after SIGTERM")

    with log.open("ab") as output:
        foreground = subprocess.Popen([str(tilly), "run", str(program)],
                                      stdout=output, stderr=output)
        try:
            deadline = time.monotonic() + 5
            while time.monotonic() < deadline:
                if foreground.poll() is not None:
                    raise AssertionError(log.read_text())
                try:
                    health = request("GET", "/health")
                    assert health[0] == 200 and health[2] == b"ok", health
                    break
                except ConnectionRefusedError:
                    time.sleep(0.05)
            else:
                raise AssertionError("foreground listener did not start")
        finally:
            foreground.terminate()
            try:
                foreground.wait(timeout=5)
            except subprocess.TimeoutExpired:
                foreground.kill()
                foreground.wait()
                raise
