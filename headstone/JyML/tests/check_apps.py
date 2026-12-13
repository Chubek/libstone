"""Cumulative Stage 7 gate for events, promises, and offline applications."""
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from browser import engine_names, run_browsers, run_standalone
from check_backend import BUILD, COMPILER, ROOT, compile_in, compile_program


FIXTURES = ROOT / 'tests/events'


def check_diagnostics(directory):
    source = directory / 'invalid.jyml'
    output = directory / 'existing.mjs'
    output.write_bytes(b'prior output\n')
    for expression, message in (
        ('html {<button on:click="alert(1)">x</button>}', r'event|handler|interpolation'),
        ('html {<p on:submit="${fun _ -> ()}">x</p>}', r'event|submit|attribute'),
        ('html {<button on:click="${fun (e : tag_keydown Event) -> ()}">x</button>}', r'event|type|handler'),
        ('html {<button on:click="${fun _ -> 1}">x</button>}', r'event|type|handler|unit'),
        ('Input.value (dom {<button>x</button>})', r'type|unif|application|tag'),
        ('Canvas.width (dom {<input>})', r'type|unif|application|tag'),
        ('Promise.catch (fun _ -> false) (Promise.resolve 7)', r'type|unif|application|promise'),
    ):
        source.write_text(f'let bad =\n  {expression};;\n', encoding='utf-8')
        result = subprocess.run([COMPILER, source.name, '-o', output.name], cwd=directory,
                                capture_output=True, timeout=30)
        diagnostic = result.stderr.decode()
        assert result.returncode == 1 and not result.stdout, (expression, diagnostic)
        located = re.match(r'^invalid\.jyml:2:(\d+): (.*)', diagnostic)
        assert located and 3 <= int(located[1]) <= len(expression) + 3, (expression, diagnostic)
        assert re.search(message, located[2], re.IGNORECASE), (expression, diagnostic)
        assert output.read_bytes() == b'prior output\n'

    result = subprocess.run([COMPILER, '--html', 'program.jyml', '-o', output.name],
                            cwd=directory, capture_output=True, timeout=30)
    assert result.returncode == 1 and not result.stdout, result
    assert b'--html cannot embed external JavaScript' in result.stderr, result.stderr
    assert output.read_bytes() == b'prior output\n'


def check_standalone(directory):
    pages = []
    examples = [ROOT / 'examples' / f'{name}.jyml' for name in ('counter', 'form', 'search')]
    for source in examples + [FIXTURES / 'escape.jyml']:
        page = directory / f'{source.stem}.html'
        compile_in(directory, '--html', '-O2', source, '-o', page.name)
        html = page.read_bytes()
        assert html == compile_in(directory, '--html', '-O2', source)
        assert html.startswith(b'<!doctype html>\n') and html.count(b'</script>') == 1
        pages.append(page)
    run_standalone(directory, pages, FIXTURES / 'offline_verify.mjs')


def main():
    with tempfile.TemporaryDirectory(dir=BUILD, prefix='apps-') as tmp:
        directory = Path(tmp)
        served = directory / 'served'
        shutil.copytree(FIXTURES, served)
        check_diagnostics(served)
        compile_program(served, 'plain')
        compile_program(served, 'optimized', '-O2')
        run_browsers(served, '''
            const {verify} = await import("./verify.mjs");
            await verify(await import("./plain.mjs"));
            await verify(await import("./optimized.mjs"));
        ''')
        check_standalone(directory)
    print(f'JyML stage 7 events, promises, and offline application tests passed ({engine_names()})')


if __name__ == '__main__':
    main()
