"""Run a module assertion in a fresh Firefox profile over loopback HTTP."""
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import os
from queue import Empty, Queue
import shutil
import subprocess
import tempfile
from threading import Thread


def run_firefox(directory, assertions):
    browser = os.environ.get('JYML_FIREFOX', 'firefox')
    if not shutil.which(browser):
        raise RuntimeError(f'Browser gate requires Firefox; cannot find {browser!r}')
    profile = directory.parent / 'firefox-profile'
    profile.mkdir()
    (directory / 'index.html').write_text('''<!doctype html>
<meta charset="utf-8">
<script type="module" src="./browser-check.mjs"></script>
''', encoding='utf-8')
    (directory / 'browser-check.mjs').write_text('''
    try {
''' + assertions + '''
        await fetch("./result", {method: "POST", body: "ok"});
    } catch (error) {
        const detail = String(error) + (error.stack ? "\\n" + error.stack : "");
        await fetch("./result", {method: "POST", body: detail});
    }
''', encoding='utf-8')
    results = Queue()

    class Handler(SimpleHTTPRequestHandler):
        def log_message(self, *_):
            pass

        def do_POST(self):
            if self.path != '/result':
                self.send_error(404)
                return
            result = self.rfile.read(int(self.headers['Content-Length'])).decode('utf-8')
            self.send_response(204)
            self.end_headers()
            results.put(result)

    with ThreadingHTTPServer(('127.0.0.1', 0), partial(Handler, directory=directory)) as server:
        thread = Thread(target=server.serve_forever)
        thread.start()
        url = f'http://127.0.0.1:{server.server_port}/index.html'
        try:
            with tempfile.TemporaryFile(dir=directory.parent) as log:
                with subprocess.Popen(
                    [browser, '--headless', '--no-remote', '--profile', str(profile), url],
                    stdout=log, stderr=subprocess.STDOUT,
                ) as process:
                    try:
                        result = results.get(timeout=45)
                    except Empty:
                        log.seek(0)
                        raise RuntimeError(f'Firefox did not report a result:\n{log.read().decode()}')
                    finally:
                        process.terminate()
                        try:
                            process.wait(timeout=5)
                        except subprocess.TimeoutExpired:
                            process.kill()
                    assert result == 'ok', result
        finally:
            server.shutdown()
            thread.join()
