#!/usr/bin/env python3
"""Independently parse the output of render_xml_test (argument: fixture binary)."""
import io
import pathlib
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
import zipfile


def rasterize(data):
    ppm = subprocess.check_output(
        ["gs", "-q", "-dSAFER", "-dBATCH", "-dNOPAUSE", "-sDEVICE=ppmraw",
         "-r72", "-sOutputFile=-", "-"], input=data, timeout=30
    )
    image = io.BytesIO(ppm)
    assert image.readline() == b"P6\n"
    dimensions = image.readline()
    while dimensions.startswith(b"#"):
        dimensions = image.readline()
    width, height = map(int, dimensions.split())
    assert image.readline().strip() == b"255"
    pixels = image.read()
    assert len(pixels) == width * height * 3

    def pixel(x, y):
        offset = (y * width + x) * 3
        return tuple(pixels[offset:offset + 3])

    return (width, height), pixel


def validate_drawing_pixels(pixel, x, y):
    assert pixel(x + 18, y + 8) == (255, 0, 0)    # transformed clip ring
    assert pixel(x + 13, y + 18) == (255, 255, 255)  # even-odd hole
    assert pixel(x + 2, y + 18) == (255, 255, 255)   # outside the clip
    assert pixel(x + 34, y + 23) == (0, 0, 255)   # paint after restore, below baseline
    assert pixel(x + 30, y + 7) == (0, 255, 0)    # cubic stroke
    assert any(all(channel < 128 for channel in pixel(x + column, y + row))
               for column in range(7) for row in range(6, 12))  # outlined label


with tempfile.TemporaryDirectory() as directory:
    subprocess.run([sys.argv[1], directory], check=True)
    root = pathlib.Path(directory)
    xhtml = (root / "document.xhtml").read_bytes()
    parsed = ET.fromstring(xhtml)
    ns = {"h": "http://www.w3.org/1999/xhtml"}
    assert parsed.find("h:head/h:title", ns).text == "Title & <é> 😀"
    assert parsed.find("h:body/h:p", ns).text == 'A & <B> "é" 😀\t\n'
    assert parsed.find("h:body/h:span", ns).get("id") == "section&one"
    with zipfile.ZipFile(root / "document.epub") as archive:
        assert archive.read("EPUB/document.xhtml") == xhtml
        for name in ("META-INF/container.xml", "EPUB/package.opf",
                     "EPUB/nav.xhtml", "EPUB/document.xhtml"):
            ET.fromstring(archive.read(name))

    ns.update(s="http://www.w3.org/2000/svg", opf="http://www.idpf.org/2007/opf")
    drawing_xhtml = (root / "drawing.xhtml").read_bytes()
    drawing_html = ET.fromstring((root / "drawing.html").read_bytes())
    drawing_doc = ET.fromstring(drawing_xhtml)
    svgs = drawing_doc.findall(".//s:svg", ns)
    assert len(svgs) == 2
    assert [ET.tostring(svg) for svg in svgs] == [
        ET.tostring(svg) for svg in drawing_html.findall(".//s:svg", ns)]
    first = svgs[0]
    assert first.get("overflow") == "hidden"
    viewbox = [float(value) for value in first.get("viewBox").split()]
    assert len(viewbox) == 4
    assert all(abs(a - b) < 0.0001 for a, b in zip(viewbox, (0, -18, 36, 27)))
    alignment = first.get("style")
    assert alignment.startswith("vertical-align:") and alignment.endswith("pt")
    assert abs(float(alignment[len("vertical-align:"):-2]) + 9) < 0.0001
    ids = [node.get("id") for node in drawing_doc.findall(".//*[@id]")]
    assert len(ids) == len(set(ids)) == 3
    for svg, clip_rule in zip(svgs, ("evenodd", None)):
        clip = svg.find("s:defs/s:clipPath", ns)
        assert clip.find("s:path", ns).get("clip-rule") == clip_rule
        assert svg.find(f".//s:g[@clip-path='url(#{clip.get('id')})']", ns) is not None
    label = first.find(".//s:g[@aria-label='A&B']", ns)
    assert len(label.findall("s:path", ns)) == 3
    with zipfile.ZipFile(root / "drawing.epub") as archive:
        assert archive.read("EPUB/document.xhtml") == drawing_xhtml
        opf = ET.fromstring(archive.read("EPUB/package.opf"))
        item = opf.find(".//opf:item[@id='document']", ns)
        assert set(item.get("properties").split()) == {"mathml", "svg"}

    if shutil.which("gs"):
        for extension in ("pdf", "ps"):
            size, pixel = rasterize((root / f"drawing.{extension}").read_bytes())
            assert size == (100, 100)
            validate_drawing_pixels(pixel, 10, 10)
            assert pixel(47, 33) == (255, 255, 255)  # outside the drawing box
        if shutil.which("rsvg-convert"):
            svg_pdf = subprocess.check_output(["rsvg-convert", "--format=pdf"],
                                              input=ET.tostring(first), timeout=30)
            size, pixel = rasterize(svg_pdf)
            assert size == (36, 27)
            validate_drawing_pixels(pixel, 0, 0)
print("independent XML and vector drawing validation passed")
