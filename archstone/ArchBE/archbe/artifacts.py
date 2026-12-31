"""Shared validated text-artifact and atomic publication policy."""
from collections.abc import Iterable, Mapping
import hashlib
import os
from pathlib import Path, PurePosixPath
import shutil
import tempfile
from archml.api import ArchMLError

_MAX_OUTPUT_FILES = 4096
_MAX_OUTPUT_BYTES = 256 * 1024 * 1024
_EXECUTABLE_OUTPUTS = frozenset(("Assembler.sh", "Linker.sh"))

def _safe_output_name(name: object) -> str:
    if not isinstance(name, str) or not name:
        raise ArchMLError("generated output names must be nonempty strings")
    if "\\" in name or any(ord(character) < 0x20 for character in name):
        raise ArchMLError(f"unsafe generated output path {name!r}")
    path = PurePosixPath(name)
    if path.is_absolute() or path.parts in ((), (".",)):
        raise ArchMLError(f"unsafe generated output path {name!r}")
    if any(part in {"", ".", ".."} for part in path.parts):
        raise ArchMLError(f"unsafe generated output path {name!r}")
    normalized = path.as_posix()
    if normalized != name or ":" in path.parts[0]:
        raise ArchMLError(f"unsafe generated output path {name!r}")
    return normalized


def _outputs(value: object, producer: str) -> dict[str, str]:
    if not isinstance(value, dict):
        raise ArchMLError(f"{producer} must return a dict[str, str]")
    if len(value) > _MAX_OUTPUT_FILES:
        raise ArchMLError(f"{producer} emitted more than {_MAX_OUTPUT_FILES} files")
    result: dict[str, str] = {}
    total = 0
    for raw_name, text in value.items():
        name = _safe_output_name(raw_name)
        if not isinstance(text, str):
            raise ArchMLError(f"{producer} emitted non-text content for {name!r}")
        try:
            size = len(text.encode("utf-8"))
        except UnicodeError as exc:
            raise ArchMLError(f"{producer} emitted invalid UTF-8 text for {name!r}") from exc
        total += size
        if total > _MAX_OUTPUT_BYTES:
            raise ArchMLError(f"generated output exceeds {_MAX_OUTPUT_BYTES} bytes")
        if name in result:
            raise ArchMLError(f"{producer} emitted duplicate output path {name!r}")
        result[name] = text

    # A file cannot also be the parent directory of another emitted file.
    names = set(result)
    for name in names:
        parts = PurePosixPath(name).parts
        for length in range(1, len(parts)):
            if PurePosixPath(*parts[:length]).as_posix() in names:
                raise ArchMLError(f"generated output paths conflict at {name!r}")
    return dict(sorted(result.items()))


def _is_relative_to(path: Path, parent: Path) -> bool:
    try:
        path.relative_to(parent)
        return True
    except ValueError:
        return False


def _check_destination(destination: Path, input_paths: Iterable[str | os.PathLike[str]]) -> None:
    try:
        resolved = destination.resolve(strict=False)
        cwd = Path.cwd().resolve()
    except (OSError, RuntimeError) as exc:
        raise ArchMLError(f"cannot resolve IR output directory {str(destination)!r}: {exc}") from exc
    if resolved == Path(resolved.anchor) or resolved == cwd:
        raise ArchMLError("refusing to replace a filesystem root or the current directory")
    for raw_input in input_paths:
        try:
            path = Path(raw_input)
            source = path.resolve(strict=False)
            parent_entry = path.parent.resolve(strict=False) / path.name
            lexical = Path(os.path.abspath(path))
        except (OSError, RuntimeError) as exc:
            raise ArchMLError(f"cannot resolve input path {str(raw_input)!r}: {exc}") from exc
        # Protect the reference as well as its target. A caller's symlink
        # inside the replaced tree is still an input path even if it points out.
        if any(_is_relative_to(candidate, resolved) for candidate in (source, parent_entry, lexical)):
            raise ArchMLError(
                f"IR output directory {str(destination)!r} would overwrite input {str(raw_input)!r}"
            )


def _tree_digest(root: Path) -> str | None:
    """Hash a regular-file-only directory, or return ``None`` if it is unsafe."""

    digest = hashlib.sha256()
    try:
        entries = sorted(root.rglob("*"), key=lambda path: path.relative_to(root).as_posix())
        for path in entries:
            if path.is_symlink():
                return None
            relative = path.relative_to(root).as_posix()
            if path.is_dir():
                digest.update(b"D\0" + relative.encode("utf-8") + b"\0")
            elif path.is_file():
                digest.update(b"F\0" + relative.encode("utf-8") + b"\0")
                if relative in _EXECUTABLE_OUTPUTS:
                    digest.update(bytes([path.stat().st_mode & 0o111]))
                digest.update(path.read_bytes())
                digest.update(b"\0")
            else:
                return None
    except (OSError, UnicodeError):
        return None
    return digest.hexdigest()


def _write_tree(root: Path, outputs: Mapping[str, str]) -> None:
    os.chmod(root, 0o755)
    directories = {PurePosixPath(name).parent for name in outputs}
    for relative in sorted(directories, key=lambda path: (len(path.parts), path.as_posix())):
        if relative == PurePosixPath("."):
            continue
        path = root.joinpath(*relative.parts)
        path.mkdir(parents=True, exist_ok=True)
        os.chmod(path, 0o755)
    for name, text in sorted(outputs.items()):
        path = root.joinpath(*PurePosixPath(name).parts)
        with path.open("w", encoding="utf-8", newline="\n") as stream:
            stream.write(text)
            stream.flush()
            os.fsync(stream.fileno())
        os.chmod(path, 0o755 if name in _EXECUTABLE_OUTPUTS else 0o644)


def write_generated_directory(
    outputs: Mapping[str, str],
    destination: str | os.PathLike[str],
    *,
    input_paths: Iterable[str | os.PathLike[str]] = (),
    force: bool = False,
) -> Path:
    """Write a generated tree transactionally and return its absolute path.

    Files are first materialized in a sibling temporary directory.  An existing
    tree with identical contents and wrapper execute bits is left untouched.
    Replacing any other nonempty tree requires ``force=True``; input paths
    are protected even with force.
    """

    normalized = _outputs(dict(outputs), "IR generator")
    target = Path(destination)
    if not target.name:
        raise ArchMLError("IR output directory must have a final path component")
    _check_destination(target, input_paths)
    try:
        parent = target.parent.resolve(strict=False)
        parent.mkdir(parents=True, exist_ok=True)
        if target.is_symlink():
            raise ArchMLError(f"refusing to replace symlink output directory {str(target)!r}")
        if target.exists() and not target.is_dir():
            raise ArchMLError(f"IR output path {str(target)!r} is not a directory")
    except ArchMLError:
        raise
    except OSError as exc:
        raise ArchMLError(f"cannot prepare IR output directory {str(target)!r}: {exc}") from exc

    temporary = Path(tempfile.mkdtemp(prefix=f".{target.name}.tmp-", dir=parent))
    backup: Path | None = None
    try:
        _write_tree(temporary, normalized)
        if target.exists():
            target_digest = _tree_digest(target)
            temporary_digest = _tree_digest(temporary)
            if target_digest is not None and target_digest == temporary_digest:
                shutil.rmtree(temporary)
                return target.resolve()
            try:
                nonempty = next(target.iterdir(), None) is not None
            except OSError as exc:
                raise ArchMLError(f"cannot inspect IR output directory {str(target)!r}: {exc}") from exc
            if nonempty and not force:
                raise ArchMLError(
                    f"IR output directory {str(target)!r} is nonempty; use --force to replace it"
                )
            backup = Path(tempfile.mkdtemp(prefix=f".{target.name}.old-", dir=parent))
            backup.rmdir()
            os.replace(target, backup)
        try:
            os.replace(temporary, target)
        except BaseException:
            if backup is not None and backup.exists() and not target.exists():
                os.replace(backup, target)
            raise
        if backup is not None:
            shutil.rmtree(backup)
        return target.resolve()
    except ArchMLError:
        raise
    except OSError as exc:
        raise ArchMLError(f"cannot write IR output directory {str(target)!r}: {exc}") from exc
    finally:
        if temporary.exists():
            shutil.rmtree(temporary, ignore_errors=True)
        if backup is not None and backup.exists():
            # A failed rollback should not delete the only old tree.
            if target.exists():
                shutil.rmtree(backup, ignore_errors=True)


write_directory = write_generated_directory
