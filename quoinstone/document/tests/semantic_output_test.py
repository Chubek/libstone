#!/usr/bin/env python3
"""Check real LaTeX-derived output with independent XML, ZIP and PDF tools.

Usage: python3 semantic_output_test.py /path/to/quoinlatex
"""
import pathlib
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
import zipfile

exe = str(pathlib.Path(sys.argv[1]).resolve())
source = br"""\title{A & B}\language{fa}\tableofcontents
\section{First}\label{one}See \ref{one}.
\begin{itemize}\item Alpha\item Beta\end{itemize}
$x^2$ \subsection{Next} End.
"""
ns = {"h": "http://www.w3.org/1999/xhtml",
      "m": "http://www.w3.org/1998/Math/MathML"}
xml_lang = "{http://www.w3.org/XML/1998/namespace}lang"

with tempfile.TemporaryDirectory(prefix="quoin-semantic-") as tmp:
    root = pathlib.Path(tmp)
    paths = {}
    for fmt in ("xhtml", "epub", "pdf"):
        paths[fmt] = root / ("output." + fmt)
        subprocess.run([exe, "-f", fmt, "-o", str(paths[fmt]), "-"],
                       input=source, check=True)
    xhtml = paths["xhtml"].read_bytes()
    doc = ET.fromstring(xhtml)
    assert doc.get("lang") == doc.get(xml_lang) == "fa"
    assert doc.find("h:head/h:title", ns).text == "A & B"
    toc = doc.find("h:body/h:nav", ns)
    assert toc.get("aria-label") == "Contents"
    links = toc.findall("h:ol/h:li/h:a", ns)
    expected = [("#heading-1", "1 First"), ("#heading-1.1", "1.1 Next")]
    assert [(a.get("href"), a.text) for a in links] == expected
    ids = {e.get("id") for e in doc.iter() if e.get("id")}
    assert all(a.get("href")[1:] in ids for a in links)
    assert doc.find(".//h:a[@href='#one']", ns).text == "1"
    assert ["".join(li.itertext()).strip()
            for li in doc.findall(".//h:body/h:ul/h:li", ns)] == ["Alpha", "Beta"]
    assert doc.find(".//m:math/m:mrow/m:msup", ns) is not None
    with zipfile.ZipFile(paths["epub"]) as archive:
        assert archive.read("EPUB/document.xhtml") == xhtml
        nav = ET.fromstring(archive.read("EPUB/nav.xhtml"))
        assert nav.get("lang") == nav.get(xml_lang) == "fa"
        nav_links = nav.findall(".//h:nav/h:ol/h:li/h:a", ns)
        assert [(a.get("href"), a.text) for a in nav_links] == [
            ("document.xhtml" + href, text) for href, text in expected]
        assert archive.testzip() is None
    fallback = root / "no-headings.epub"
    subprocess.run([exe, "-f", "epub", "-o", str(fallback), "-"],
                   input=br"\title{No headings}Body.", check=True)
    with zipfile.ZipFile(fallback) as archive:
        nav = ET.fromstring(archive.read("EPUB/nav.xhtml"))
        links = nav.findall(".//h:nav/h:ol/h:li/h:a", ns)
        assert [(a.get("href"), a.text) for a in links] == [
            ("document.xhtml", "No headings")]
    if shutil.which("pdfinfo"):
        info = subprocess.check_output(["pdfinfo", str(paths["pdf"])], text=True)
        assert any(line.startswith("Tagged:") and line.split()[-1] == "no"
                   for line in info.splitlines()), info
    if shutil.which("pdftotext"):
        text = subprocess.check_output(["pdftotext", str(paths["pdf"]), "-"], text=True)
        assert all(word in text for word in ("First", "Alpha", "Beta", "Next")), text
print("semantic output checks passed (not an accessibility conformance audit)")
