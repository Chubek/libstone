#!/usr/bin/env python3
"""Independently parse the output of render_xml_test (argument: fixture binary)."""
import pathlib
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
import zipfile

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
print("independent XHTML and EPUB XML validation passed")
