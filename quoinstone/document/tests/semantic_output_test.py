#!/usr/bin/env python3
"""Check real LaTeX-derived output with independent XML, ZIP and PDF tools.

Usage: python3 semantic_output_test.py /path/to/quoinlatex
"""
import pathlib
import re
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
        assert any(line.startswith("Tagged:") and line.split()[-1] == "yes"
                   for line in info.splitlines()), info
        structure = subprocess.check_output(["pdfinfo", "-struct", str(paths["pdf"])], text=True)
        for role in ("Document", "H1", "H2", "L", "LI", "LBody"):
            assert role in structure, structure
    raw_pdf = paths["pdf"].read_bytes()
    for token in (b"/StructTreeRoot", b"/ParentTree", b"/StructParents", b"/MCID", b"/ActualText"):
        assert token in raw_pdf, token
    # Verify the generated number-tree indices map each page MCID to a real
    # structure element whose MCR points back to the same page and MCID.
    pt_ref = re.search(rb"/ParentTree (\d+) 0 R", raw_pdf).group(1)
    def pdf_object(ref):
        return re.search(rb"(?m)^" + ref + rb" 0 obj\r?\n(.*?)\r?\nendobj", raw_pdf, re.S).group(1)
    entries = dict(re.findall(rb"(\d+) \[([^]]*)\]", pdf_object(pt_ref)))
    pages = re.findall(rb"(?m)^(\d+) 0 obj\r?\n<< /Type /Page /Parent .*?/StructParents (\d+) .*?/Contents (\d+) 0 R >>", raw_pdf)
    assert entries and len(entries) == len(pages)
    for page_ref, parent_key, content_ref in pages:
        parents = re.findall(rb"(\d+) 0 R", entries[parent_key])
        content = pdf_object(content_ref)
        mcids = [int(n) for n in re.findall(rb"/MCID (\d+) /ActualText", content)]
        assert mcids == list(range(len(parents)))
        for index, element in enumerate(parents):
            mcr = rb"/Pg " + page_ref + rb" 0 R /MCID " + str(index).encode() + rb"(?:\s|>)"
            assert re.search(mcr, pdf_object(element)), (page_ref, index, element)
    if shutil.which("pdftotext"):
        text = subprocess.check_output(["pdftotext", str(paths["pdf"]), "-"], text=True)
        assert all(word in text for word in ("First", "Alpha", "Beta", "Next")), text
print("semantic output checks passed (not an accessibility conformance audit)")
