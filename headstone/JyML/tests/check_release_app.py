"""Verify the standalone multi-module release application in both engines."""
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from browser import RELEASE_ENGINES, run_standalone
from check_backend import BUILD, COMPILER, ROOT, compile_in


EXAMPLE = ROOT / 'examples/release'
VERIFIER = ROOT / 'tests/release/verify.mjs'


def check_import_diagnostic(directory, page):
    source = directory / 'trails.jyml'
    original = source.read_text(encoding='utf-8')
    expected_line = next(i for i, line in enumerate(original.splitlines(), start=1)
                         if 'hidden="${available}"' in line)
    source.write_text(original.replace('hidden="${available}"', 'hidden="${name}"'), encoding='utf-8')
    prior = page.read_bytes()
    result = subprocess.run(
        [COMPILER, '--html', 'main.jyml', '-o', page.name],
        cwd=directory, capture_output=True, timeout=30,
    )
    diagnostic = result.stderr.decode()
    assert result.returncode == 1 and not result.stdout, result
    assert re.search(rf'(?m)^.*trails\.jyml:{expected_line}:\d+: .*?(bool|attribute|type)',
                     diagnostic, re.IGNORECASE), diagnostic
    assert page.read_bytes() == prior


def main():
    with tempfile.TemporaryDirectory(dir=BUILD, prefix='release-app-') as tmp:
        directory = Path(tmp)
        shutil.copytree(EXAMPLE, directory, dirs_exist_ok=True)
        pages = []
        for name, options in (('trails', ()), ('trails-optimized', ('-O2',))):
            page = directory / f'{name}.html'
            compile_in(directory, '--html', *options, 'main.jyml', '-o', page.name)
            assert page.read_bytes() == compile_in(directory, '--html', *options, 'main.jyml')
            pages.append(page)
        check_import_diagnostic(directory, pages[0])
        run_standalone(directory, pages, VERIFIER, RELEASE_ENGINES)
    print('JyML stage 8 release application passed (offline Firefox and Chromium, default and -O2)')


if __name__ == '__main__':
    main()
