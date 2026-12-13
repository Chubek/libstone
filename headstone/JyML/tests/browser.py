"""Run browser assertions in fresh headless profiles."""
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import os
from pathlib import Path
from queue import Empty, Queue
import shutil
import subprocess
import tempfile
from threading import Thread


RELEASE_ENGINES = ('firefox', 'chromium')
ENGINE_NAMES = {'firefox': 'Firefox', 'chromium': 'Chromium'}


def selected_engines():
    engines = tuple(name.strip() for name in os.environ.get('JYML_BROWSERS', 'firefox').split(','))
    if set(engines) - ENGINE_NAMES.keys() or len(set(engines)) != len(engines):
        raise RuntimeError('JYML_BROWSERS must list distinct engines: firefox, chromium')
    return engines


def engine_names():
    return ' and '.join(ENGINE_NAMES[engine] for engine in selected_engines())


def browser_executable(engine):
    env = f'JYML_{engine.upper()}'
    defaults = ('firefox',) if engine == 'firefox' else (
        'chromium', 'chromium-browser', 'google-chrome', '/opt/google/chrome/google-chrome',
    )
    for candidate in (os.environ[env],) if env in os.environ else defaults:
        executable = shutil.which(candidate)
        if executable:
            return str(Path(executable).absolute())
    raise RuntimeError(f'Browser gate requires {ENGINE_NAMES[engine]}; set {env} to its executable')


def browser_command(engine, profile):
    browser = browser_executable(engine)
    if engine == 'firefox':
        return [browser, '--headless', '--no-remote', '--profile', str(profile)]
    return [browser, '--headless', '--disable-background-networking', '--no-first-run',
            f'--user-data-dir={profile}']


def run_standalone(directory, pages, verifier, engines=None):
    if engines is None:
        engines = selected_engines()
    for engine in engines:
        profile = directory / f'offline-{engine}-profile'
        profile.mkdir()
        command = browser_command(engine, profile)
        subprocess.run(
            ['node', Path(__file__).with_name('offline_browser.mjs'), engine,
             verifier, *pages, '--', *command],
            cwd=directory, check=True, timeout=65,
        )


def run_browsers(directory, assertions):
    """Run an ES module assertion over a local-only HTTP server in each selected engine."""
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

    for engine in selected_engines():
        profile = directory.parent / f'{engine}-profile'
        profile.mkdir()
        run_http(directory, browser_command(engine, profile), ENGINE_NAMES[engine])


def run_http(directory, command, name):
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
                    [*command, url],
                    stdout=log, stderr=subprocess.STDOUT,
                ) as process:
                    try:
                        result = results.get(timeout=45)
                    except Empty:
                        log.seek(0)
                        raise RuntimeError(f'{name} did not report a result:\n{log.read().decode(errors="replace")}')
                    finally:
                        process.terminate()
                        try:
                            process.wait(timeout=5)
                        except subprocess.TimeoutExpired:
                            process.kill()
                    assert result == 'ok', f'{name}: {result}'
        finally:
            server.shutdown()
            thread.join()
