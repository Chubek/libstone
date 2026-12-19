#!/usr/bin/env python3
"""Verify DESTDIR install, relocation, SDK replay, and uninstall."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]


def run(*args, cwd, **kwargs):
    return subprocess.run(args, cwd=cwd, check=True, **kwargs)


with tempfile.TemporaryDirectory(prefix='jyml-install-') as temporary:
    work = Path(temporary)
    destdir = work / 'stage'
    prefix = destdir / 'opt/Jy ML'
    flags = ('--destdir', destdir, '--prefix', '/opt/Jy ML')
    package = sys.executable, ROOT / 'scripts/package.py'
    run(*package, 'install', *flags, cwd=work)

    unrelated = prefix / 'bin/other-tool'
    unrelated.write_text('leave me here', encoding='utf-8')
    source = work / 'sample.jyml'
    source.write_text('let counter = ref 40\nlet () = counter := !counter + 2\nlet answer = !counter\n',
                      encoding='utf-8')
    moved = work / 'relocated tree'
    prefix.rename(moved)
    compiler = moved / 'bin/jymlc'
    env = dict(os.environ, PATH=f'{compiler.parent}:{os.environ["PATH"]}')
    env.pop('AM8_TARGETS', None)
    env.pop('PYTHONPATH', None)
    assert shutil.which('jymlc', path=env['PATH']) == str(compiler)
    assert run('jymlc', '--version', cwd=work, env=env, capture_output=True).stdout.startswith(b'jymlc ')

    output = work / 'answer.mjs'
    amir = work / 'answer.json'
    run('jymlc', source, '-o', output, cwd=work, env=env)
    run('jymlc', '--emit-amir', source, '-o', amir, cwd=work, env=env)
    sdk_env = dict(env, PYTHONPATH=str(moved / 'lib/jyml/am8/SDK'), PYTHONDONTWRITEBYTECODE='1')
    replay = run(sys.executable, '-m', 'am8sdk', 'adapt', '-t', 'JavaScript', amir,
                 cwd=work, env=sdk_env, capture_output=True).stdout
    assert replay == output.read_bytes()
    repl = run('jymlc', '--repl', cwd=work, env=env, input=b'let answer = 42;;\nanswer;;\n',
               capture_output=True)
    assert repl.stdout.endswith(b'- : int = 42\n'), repl

    assert shutil.which('jybuild', path=env['PATH']) == str(compiler.parent / 'jybuild')
    platform = work / 'platform.jyml'
    platform.write_text('import "std:Basis";; let answer = Basis.Int.format 42;;', encoding='utf-8')
    run('jymlc', platform, '-o', work / 'platform.mjs', cwd=work, env=env)
    run('node', '--input-type=module', '-e',
        'import {answer} from "./platform.mjs"; if (answer !== "42") process.exit(1);', cwd=work)
    (work / 'Jyfile').write_text('{"name":"installed","targets":{"main":{"entry":"platform.jyml","output":"build/main.mjs"}}}')
    run('jybuild', 'build', cwd=work, env=env)
    assert (work / 'build/main.mjs').is_file()

    moved.rename(prefix)
    run('node', '--input-type=module', '-e',
        'import {answer} from "./answer.mjs"; if (answer !== 42n) process.exit(1);', cwd=work)
    manifest = prefix / 'lib/jyml/install-files'
    saved = manifest.with_name('saved-install-files')
    manifest.rename(saved)
    manifest.symlink_to(unrelated)
    for command in ('install', 'uninstall'):
        rejected = subprocess.run([*package, command, *flags], cwd=work, capture_output=True)
        assert rejected.returncode == 1 and b'not a regular install manifest' in rejected.stderr
    assert unrelated.read_text(encoding='utf-8') == 'leave me here'
    manifest.unlink()
    saved.rename(manifest)
    run(*package, 'uninstall', *flags, cwd=work)
    run(*package, 'uninstall', *flags, cwd=work)
    assert not (prefix / 'bin/jymlc').is_symlink()
    assert not (prefix / 'bin/jybuild').is_symlink()
    assert not (prefix / 'lib/jyml').exists()
    assert unrelated.read_text(encoding='utf-8') == 'leave me here'

    plain = work / 'plain-prefix'
    flags = ('--destdir', '', '--prefix', plain)
    run(*package, 'install', *flags, cwd=work)
    assert (plain / 'bin/jymlc').is_symlink()
    run(*package, 'uninstall', *flags, cwd=work)
    assert not (plain / 'bin/jymlc').is_symlink()

print('JyML installation checks passed')
