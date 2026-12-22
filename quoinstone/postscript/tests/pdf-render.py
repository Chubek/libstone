import pathlib
import re
import subprocess
import sys
import tempfile
import zlib


driver, fixture = sys.argv[1:3]


def convert(source):
    return subprocess.run([driver, "--pdf"], input=source, capture_output=True, timeout=30)


def rejected(source, status, message):
    result = convert(source)
    assert result.returncode == status and not result.stdout, result
    assert message in result.stderr, result.stderr


source = pathlib.Path(fixture).read_bytes()
result = convert(source)
assert result.returncode == 0, result.stderr
assert result.stderr == b"PDF fixture\n", result.stderr
assert result.stdout.startswith(b"%PDF-1.4\n"), result.stdout[:100]
assert result.stdout.endswith(b"%%EOF\n"), result.stdout[-100:]

# Check stream lengths and decoding without relying on an external PDF tool.
streams = list(re.finditer(
    rb"<<\s*/Length\s+(\d+)(\s*/Filter\s*/FlateDecode)?\s*>>\s*stream\r?\n",
    result.stdout,
))
assert len(streams) == 3, len(streams)
assert any(stream.group(2) for stream in streams), "fixture should compress"
assert any(not stream.group(2) for stream in streams), "blank page should remain unfiltered"
for stream in streams:
    start = stream.end()
    end = start + int(stream.group(1))
    assert result.stdout[end:].startswith(b"\nendstream")
    data = result.stdout[start:end]
    if stream.group(2):
        data = zlib.decompress(data)
    if data:
        assert b"q\n" in data and b"Q\n" in data

# Binary compressed data must not invalidate object offsets.
xref_offset = int(re.search(rb"startxref\s+(\d+)\s+%%EOF", result.stdout).group(1))
xref = result.stdout[xref_offset:]
header = re.match(rb"xref\s+0\s+(\d+)\s*\n", xref)
assert header
entries = xref[header.end():].splitlines()
for object_id in range(1, int(header.group(1))):
    offset = int(entries[object_id][:10])
    assert result.stdout[offset:].startswith(f"{object_id} 0 obj".encode())

rejected(b"0 0 10 10 rectfill", 2, b"emitted no pages")
rejected(b"showpage 1 (wrong type) add", 1, b"typecheck at byte")
rejected(b"<< /PageSize [15000 100] >> setpagedevice showpage", 2, b"page dimensions")
rejected(b"""
  showpage
  << /PatternType 1 /PaintType 1 /TilingType 2 /BBox [0 0 5 5] /XStep 5 /YStep 5
     /PaintProc {pop 0 0 4 4 rectfill} >> matrix makepattern setpattern
  0 0 20 20 rectfill showpage
""", 2, b"page 2: PDF patterns are unsupported")


def raster_checks(rasterizer, pdf):
    white, red, green, blue, black = (
        (255, 255, 255), (255, 0, 0), (0, 255, 0), (0, 0, 255), (0, 0, 0)
    )
    with tempfile.TemporaryDirectory() as work:
        work = pathlib.Path(work)
        path = work / "fixture.pdf"
        path.write_bytes(pdf)
        rendered = subprocess.run(
            [rasterizer, "-r", "72", path, work / "page"],
            check=True, capture_output=True, timeout=30,
        )
        assert not rendered.stderr, rendered.stderr
        ppm = sorted(work.glob("page-*.ppm"))
        assert len(ppm) == 3, ppm

        def image(index, width, height):
            contents = ppm[index].read_bytes()
            header = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\n", contents)
            assert header and tuple(map(int, header.groups())) == (width, height)
            pixels = contents[header.end():]
            assert len(pixels) == width * height * 3

            def sample(x, y):
                offset = 3 * ((height - 1 - y) * width + x)
                return tuple(pixels[offset:offset + 3])

            return sample, pixels

        page1, _ = image(0, 144, 144)
        for x, y, expected in [
            (12, 118, red), (38, 110, black), (50, 110, white),
            (90, 112, green), (104, 108, white), (126, 112, white),
            (100, 60, blue), (100, 80, white),
            (19, 22, white), (25, 26, black), (25, 30, white), (32, 22, white),
        ]:
            assert page1(x, y) == expected, (x, y, page1(x, y), expected)

        page2, _ = image(1, 96, 72)
        r, g, b = page2(20, 20)
        # CMYK is color managed, so allow different installed profiles.
        assert r > 150 and r > 2 * max(g, b), (r, g, b)
        assert page2(4, 20) == white
        assert page2(60, 25) == black and page2(66, 25) == white
        assert page2(76, 19) == black and page2(78, 19) == white
        assert page2(84, 19) == black

        _, blank = image(2, 96, 72)
        assert all(component == 255 for component in blank)


if len(sys.argv) > 3:
    raster_checks(sys.argv[3], result.stdout)
