"""Rebuild and verify the source and runtime distributions without downloads."""
from pathlib import Path
import os
import re
import subprocess
import sys
import tarfile
import tempfile

from release_tools import release_environment


ROOT = Path(__file__).resolve().parents[1]


def release():
    if not __debug__:
        raise RuntimeError('release checks require Python assertions; unset PYTHONOPTIMIZE')
    env = release_environment()
    env.update(JYML_BROWSERS='firefox,chromium', PYTHONNOUSERSITE='1')
    env.pop('PYTHONOPTIMIZE', None)
    # This subprocess tree makes its own scheduling decisions. It cannot
    # inherit the invoking make's jobserver file descriptors through Python.
    for key in ('MAKEFLAGS', 'MFLAGS', 'MAKELEVEL'):
        env.pop(key, None)
    make = os.environ.get('JYML_MAKE', 'make')

    def run(*command, cwd=ROOT, timeout=360):
        subprocess.run(command, cwd=cwd, env=env, check=True, timeout=timeout)

    def output(*command, cwd=ROOT):
        return subprocess.check_output(command, cwd=cwd, env=env, timeout=40)

    def package(project, mode, path):
        run(sys.executable, project / 'scripts/package.py', mode, '--output', path, cwd=project)

    def extract(archive, parent):
        parent.mkdir()
        with tarfile.open(archive, 'r:gz') as bundle:
            bundle.extractall(parent, filter='data')
        [directory] = parent.iterdir()
        return directory

    def compiler_snapshot(project):
        cli = project / 'build/jymlc'
        source = 'examples/release/main.jyml'
        captures = {name: (project / 'build' / name).read_bytes() for name in
                    ('Compiler.hpp', 'MarkupEntities.am8', 'EventCatalog.am8')}
        for mode in ('--emit-ast', '--emit-typed-ir', '--emit-anf', '--emit-amir', '--emit-js-ast'):
            captures[mode] = output(cli, mode, '-O2', source, cwd=project)
        captures['module'] = output(cli, '-O2', source, cwd=project)
        captures['html'] = output(cli, '--html', '-O2', source, cwd=project)
        return captures

    def check_installed(prefix, client, name):
        cli = prefix / 'bin/jymlc'
        assert output(cli, '--version', cwd=client).endswith(b' 1.0.0\n')
        artifact = client / f'{name}.mjs'
        run(cli, '-O2', 'answer.jyml', '-o', artifact, cwd=client, timeout=30)
        run('node', '--input-type=module', '-e',
            'const {answer} = await import(process.argv[1]); if (answer !== 42n) process.exit(1);',
            artifact.as_uri(), cwd=client, timeout=20)

    def check_language_completion(project):
        cli = project / 'build/jymlc'
        output_file = project / 'build/opaque-alias.mjs'
        failures = []
        alias = subprocess.run(
            [cli, 'tests/release/opaque-alias.jyml', '-o', output_file],
            cwd=project, env=env, capture_output=True, text=True, timeout=30,
        )
        if alias.returncode:
            failures.append(alias.stderr.strip())
        else:
            run('node', '--input-type=module', '-e',
                'const {answer} = await import(process.argv[1]); if (answer !== 42n) process.exit(1);',
                output_file.as_uri(), cwd=project, timeout=20)

        escaped = subprocess.run(
            [cli, '--check', 'tests/release/opaque-escape.jyml'],
            cwd=project, env=env, capture_output=True, text=True, timeout=30,
        )
        if escaped.returncode != 1 or not re.search(r'opaque-escape\.jyml:6:\d+:', escaped.stderr):
            failures.append(escaped.stderr.strip() or
                            'opaque-escape.jyml: abstract signature exposed its implementation type')

        tail_file = project / 'build/higher-order-tail.mjs'
        tail = subprocess.run(
            [cli, 'tests/release/higher-order-tail.jyml', '-o', tail_file],
            cwd=project, env=env, capture_output=True, text=True, timeout=30,
        )
        if tail.returncode:
            failures.append(tail.stderr.strip())
        else:
            execution = subprocess.run(
                ['node', '--input-type=module', '-e', '''
                    try {
                        const {answer} = await import(process.argv[1]);
                        if (answer !== 100000n) throw Error(`got ${answer}, expected 100000`);
                    } catch (error) {
                        console.error(error.message);
                        process.exitCode = 1;
                    }
                ''', tail_file.as_uri()],
                cwd=project, env=env, capture_output=True, text=True, timeout=30,
            )
            if execution.returncode:
                failures.append(f'higher-order-tail.jyml: {execution.stderr.strip()}')
        if failures:
            raise RuntimeError('Release language checks failed:\n' + '\n'.join(failures))

    build = ROOT / 'build'
    build.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=build, prefix='release-') as name:
        work = Path(name)
        env['TMPDIR'] = str(work)
        first_source = work / 'source.tar.gz'
        second_source = work / 'source-repeat.tar.gz'
        package(ROOT, 'dist-source', first_source)
        package(ROOT, 'dist-source', second_source)
        assert first_source.read_bytes() == second_source.read_bytes(), 'source archive changed'

        repository = extract(first_source, work / 'source')
        project = repository / 'headstone/JyML'
        sdk = repository / 'cornerstone/Amalgam8/SDK'
        assert not (project / 'build').exists(), 'source archive contains build artifacts'
        run(make, '-j2', 'check', cwd=project)
        run(sys.executable, '-m', 'unittest', 'discover', '-s', 'tests', cwd=sdk)
        run(sys.executable, 'tests/check_editors.py', cwd=project)

        first = compiler_snapshot(project)
        runtime = work / 'runtime.tar.gz'
        package(project, 'dist-runtime', runtime)
        run(make, 'clean', cwd=project)
        run(make, '-j2', 'all', cwd=project)
        for artifact, contents in compiler_snapshot(project).items():
            assert contents == first[artifact], f'repeat build changed {artifact}'
        repeated_runtime = work / 'runtime-repeat.tar.gz'
        package(project, 'dist-runtime', repeated_runtime)
        assert runtime.read_bytes() == repeated_runtime.read_bytes(), 'runtime archive changed'
        print('Repeat compiler outputs and both distributions are byte-identical', flush=True)

        scratch = Path('/tmp/opencode')
        with tempfile.TemporaryDirectory(prefix='jyml-installed-',
                                         dir=scratch if scratch.is_dir() else None) as installed:
            isolated = Path(installed)
            client = isolated / 'client'
            client.mkdir()
            (client / 'answer.jyml').write_text('let add n = n + 20;; let answer = add 22;;\n',
                                               encoding='utf-8')
            runtime_prefix = extract(runtime, isolated / 'runtime')
            check_installed(runtime_prefix, client, 'archive')

            prefix = isolated / 'install'
            run(make, 'install', f'PREFIX={prefix}', cwd=project)
            check_installed(prefix, client, 'installed')
            sentinel = prefix / 'lib/jyml/other-tool'
            sentinel.write_text('leave this file in place\n', encoding='utf-8')
            run(make, 'uninstall', f'PREFIX={prefix}', cwd=project)
            assert not (prefix / 'bin/jymlc').is_symlink()
            assert not (prefix / 'lib/jyml/build/parser').exists()
            assert sentinel.read_text(encoding='utf-8') == 'leave this file in place\n'
        check_language_completion(project)
    print('JyML release verification passed (source, runtime, installation, and both browsers)')


if __name__ == '__main__':
    try:
        release()
    except (OSError, RuntimeError, subprocess.SubprocessError) as error:
        raise SystemExit(str(error))
