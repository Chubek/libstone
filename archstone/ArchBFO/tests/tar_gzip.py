"""Header-profile checks against Python's tarfile and gzip implementations.

Run from the ArchBFO directory: python3 tests/tar_gzip.py /path/to/archbfo
These profiles do not claim to validate or enumerate complete archives.
"""
import gzip
import io
import os
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile

cli = str(Path(sys.argv[1]).resolve())
formats = Path("formats").resolve()
env = dict(os.environ, ARCHBFO_FORMAT_PATH=str(formats))


def run(*args, ok=True):
    result = subprocess.run([cli, *map(str, args)], env=env, text=True,
                            capture_output=True)
    if (result.returncode == 0) != ok:
        raise AssertionError((args, result.stdout, result.stderr))
    return result.stdout


with tempfile.TemporaryDirectory(prefix="archbfo-tar-gzip-",
                                 dir="/tmp/opencode" if Path("/tmp/opencode").is_dir() else None) as temp:
    temp = Path(temp)
    archive = temp / "sample.tar"
    with tarfile.open(archive, "w", format=tarfile.USTAR_FORMAT) as tar:
        for name, data in [("first.txt", b"first"), ("second.txt", b"second")]:
            info = tarfile.TarInfo(name)
            info.size = len(data)
            tar.addfile(info, io.BytesIO(data))
    tar_bytes = archive.read_bytes()
    with tarfile.open(archive) as tar:
        assert tar.getnames() == ["first.txt", "second.txt"]
    text = run("inspect", archive)
    assert text.startswith("tar ") and "name=first.txt" in text
    assert "size=0x200" in text and "second.txt" not in text
    short_tar = temp / "short.tar"
    short_tar.write_bytes(tar_bytes[:511])
    run("verify", short_tar, "--format", "tar", ok=False)
    bad_magic = temp / "bad.tar"
    bad_magic.write_bytes(tar_bytes[:257] + b"bad" + tar_bytes[260:])
    run("verify", bad_magic, "--format", "tar", ok=False)

    compressed = temp / "sample.gz"
    compressed.write_bytes(gzip.compress(b"independent gzip fixture", mtime=0))
    assert gzip.decompress(compressed.read_bytes()) == b"independent gzip fixture"
    text = run("inspect", compressed)
    assert text.startswith("gzip ") and "size=0xa" in text and "method=0x8" in text
    short_gzip = temp / "short.gz"
    short_gzip.write_bytes(compressed.read_bytes()[:17])
    run("verify", short_gzip, "--format", "gzip", ok=False)
    bad_flags = bytearray(compressed.read_bytes())
    bad_flags[3] |= 0x20
    invalid = temp / "bad.gz"
    invalid.write_bytes(bad_flags)
    run("verify", invalid, "--format", "gzip", ok=False)

    # FNAME and concatenated members are legal, but only the first fixed
    # header is interpreted. The profile does not validate the trailer.
    named = io.BytesIO()
    with gzip.GzipFile(filename="source.txt", fileobj=named, mode="wb", mtime=0) as stream:
        stream.write(b"named")
    named_bytes = named.getvalue()
    assert named_bytes[3] & 8
    concatenated = temp / "concatenated.gz"
    concatenated.write_bytes(named_bytes + compressed.read_bytes())
    assert gzip.decompress(concatenated.read_bytes()) == b"namedindependent gzip fixture"
    text = run("inspect", concatenated, "--format", "gzip")
    assert "flags=0x8" in text and text.count("headers[") == 1
    damaged = bytearray(compressed.read_bytes())
    damaged[-8] ^= 1
    invalid.write_bytes(damaged)
    run("verify", invalid, "--format", "gzip")
    try:
        gzip.decompress(damaged)
        raise AssertionError("gzip reference accepted a bad CRC")
    except gzip.BadGzipFile:
        pass

    # The binary descriptor representation must preserve these source programs.
    for name in ("tar", "gzip"):
        binary = temp / (name + ".bfoir")
        copy = temp / (name + "-copy.bfoir")
        run("compile", formats / (name + ".abfo"), "-o", binary)
        run("compile", binary, "-o", copy)
        assert binary.read_bytes() == copy.read_bytes()

print("tar and gzip header-profile checks passed")
