#!/usr/bin/env python3
"""Install JyML or create self-contained source and runtime archives."""
import argparse
import gzip
import os
from pathlib import Path
import shutil
import stat
import tarfile
import tempfile

from jymlc import ROOT, VERSION


REPO = ROOT.parents[1]
AM8 = REPO / 'cornerstone/Amalgam8'
LAUNCHERS = {name: f'../lib/jyml/scripts/{name}.py' for name in ('jymlc', 'jybuild')}
MANIFEST = Path('lib/jyml/install-files')


def files_below(directory):
    for path in sorted(directory.rglob('*')):
        relative = path.relative_to(directory)
        if path.is_file() and all(not part.startswith('.') and part not in ('__pycache__', 'build')
                                  for part in relative.parts):
            yield path


def source_files():
    yield REPO / 'LICENSE'
    yield REPO / 'firestone/libdsl/LibDSL.hpp'
    yield from sorted(AM8.glob('*.hpp'))
    for folder in ('catalog', 'targets', 'SDK'):
        yield from files_below(AM8 / folder)
    for name in ('Makefile', 'README.md', 'STATUS.md', 'AGENTS.md'):
        yield ROOT / name
    for folder in ('src', 'scripts', 'runtime', 'examples', 'tests', 'docs', 'addons', 'stdlib'):
        yield from files_below(ROOT / folder)


def runtime_files():
    base = Path('lib/jyml')
    yield ROOT / 'build/parser', base / 'build/parser', 0o755
    yield ROOT / 'scripts/jymlc.py', base / 'scripts/jymlc.py', 0o755
    yield ROOT / 'scripts/jybuild.py', base / 'scripts/jybuild.py', 0o755
    yield ROOT / 'scripts/repl.mjs', base / 'scripts/repl.mjs', 0o644
    yield REPO / 'LICENSE', base / 'LICENSE', 0o644
    for path in files_below(ROOT / 'runtime'):
        yield path, base / 'runtime' / path.relative_to(ROOT / 'runtime'), 0o644
    for path in files_below(ROOT / 'stdlib'):
        yield path, base / 'stdlib' / path.relative_to(ROOT / 'stdlib'), 0o644
    for folder in ('SDK/am8sdk', 'targets'):
        for path in files_below(AM8 / folder):
            yield path, base / 'am8' / path.relative_to(AM8), 0o644


def existing_manifest(prefix):
    manifest = prefix / MANIFEST
    check_directories(prefix, MANIFEST.parent)
    if manifest.is_symlink() or (manifest.exists() and not manifest.is_file()):
        raise ValueError(f'{manifest} is not a regular install manifest')
    if not manifest.is_file():
        return []
    paths = [Path(line) for line in manifest.read_text(encoding='utf-8').splitlines()]
    for path in paths:
        if path == MANIFEST or MANIFEST.parent not in path.parents or '..' in path.parts:
            raise ValueError(f'invalid install manifest entry: {path}')
        check_directories(prefix, path.parent)
    return paths


def check_directories(prefix, relative):
    directory = prefix
    for name in relative.parts:
        directory /= name
        if directory.is_symlink() or (directory.exists() and not directory.is_dir()):
            raise ValueError(f'{directory} is not a regular install directory')


def check_launcher(path, target):
    if os.path.lexists(path) and (not path.is_symlink() or os.readlink(path) != target):
        raise ValueError(f'{path} already exists and is not the JyML launcher')


def write_manifest(prefix, paths):
    destination = prefix / MANIFEST
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as sibling:
        manifest = Path(sibling) / MANIFEST.name
        manifest.write_text(''.join(f'{path}\n' for path in sorted(paths)), encoding='utf-8')
        manifest.replace(destination)


def install(prefix):
    check_directories(prefix, Path('bin'))
    for name, target in LAUNCHERS.items():
        check_launcher(prefix / 'bin' / name, target)
    old_files = set(existing_manifest(prefix))
    payload = list(runtime_files())
    paths = {relative for _, relative, _ in payload}
    with tempfile.TemporaryDirectory() as temporary:
        staged = Path(temporary)
        for source, relative, mode in payload:
            destination = staged / relative
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, destination)
            destination.chmod(mode)
        for _, relative, _ in payload:
            destination = prefix / relative
            check_directories(prefix, relative.parent)
            if os.path.lexists(destination) and relative not in old_files:
                raise ValueError(f'{destination} already exists outside the JyML install manifest')
        # Record ownership before publication so a failed copy can be
        # uninstalled or retried without mistaking partial files for user files.
        write_manifest(prefix, paths | old_files)
        for _, relative, _ in payload:
            destination = prefix / relative
            destination.parent.mkdir(parents=True, exist_ok=True)
            with tempfile.TemporaryDirectory(dir=destination.parent) as sibling:
                candidate = Path(sibling) / destination.name
                shutil.copy2(staged / relative, candidate)
                candidate.replace(destination)
    if old_files - paths:
        remove_files(prefix, old_files - paths)
        write_manifest(prefix, paths)
    (prefix / 'bin').mkdir(parents=True, exist_ok=True)
    for name, target in LAUNCHERS.items():
        launcher = prefix / 'bin' / name
        if not launcher.is_symlink():
            launcher.symlink_to(target)


def remove_files(prefix, paths):
    directories = set()
    for path in paths:
        (prefix / path).unlink(missing_ok=True)
        for parent in path.parents:
            if parent == MANIFEST.parent or MANIFEST.parent in parent.parents:
                directories.add(parent)
    for directory in sorted(directories, key=lambda path: len(path.parts), reverse=True):
        path = prefix / directory
        if path.is_dir() and not any(path.iterdir()):
            path.rmdir()


def uninstall(prefix):
    check_directories(prefix, Path('bin'))
    for name, target in LAUNCHERS.items():
        check_launcher(prefix / 'bin' / name, target)
    paths = existing_manifest(prefix)
    for name in LAUNCHERS:
        (prefix / 'bin' / name).unlink(missing_ok=True)
    remove_files(prefix, paths)
    (prefix / MANIFEST).unlink(missing_ok=True)
    install_dir = prefix / MANIFEST.parent
    if install_dir.is_dir() and not any(install_dir.iterdir()):
        install_dir.rmdir()


def add_entry(archive, path, name):
    info = archive.gettarinfo(str(path), str(name))
    info.uid = info.gid = info.mtime = 0
    info.uname = info.gname = ''
    if info.isfile():
        info.mode = 0o755 if info.mode & stat.S_IXUSR else 0o644
        with path.open('rb') as contents:
            archive.addfile(info, contents)
    else:
        archive.addfile(info)


def distribute(output, runtime):
    top = Path(f'jyml-{VERSION}' + ('-runtime' if runtime else ''))
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as temporary:
        temporary = Path(temporary)
        if runtime:
            root = temporary / 'prefix'
            install(root)
            files = sorted(path for path in root.rglob('*') if path.is_file() or path.is_symlink())
        else:
            root = REPO
            files = source_files()
        candidate = temporary / 'archive'
        with candidate.open('wb') as stream, gzip.GzipFile(filename='', mode='wb', fileobj=stream,
                                                            mtime=0) as compressed:
            with tarfile.open(fileobj=compressed, mode='w') as archive:
                for path in files:
                    add_entry(archive, path, top / path.relative_to(root))
        candidate.replace(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    for command in ('install', 'uninstall'):
        sub = commands.add_parser(command)
        sub.add_argument('--prefix', type=Path, default=Path('/usr/local'))
        sub.add_argument('--destdir', default='')
    for command in ('dist-source', 'dist-runtime'):
        commands.add_parser(command).add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    try:
        if args.command.startswith('dist-'):
            distribute(args.output, args.command == 'dist-runtime')
        else:
            if not args.prefix.is_absolute() or '..' in args.prefix.parts:
                raise ValueError('--prefix must be an absolute path without ".."')
            prefix = args.prefix
            if args.destdir:
                prefix = Path(args.destdir) / prefix.relative_to(prefix.anchor)
            (install if args.command == 'install' else uninstall)(prefix)
    except (OSError, ValueError) as exc:
        parser.exit(1, f'{args.command}: {exc}\n')


if __name__ == '__main__':
    main()
