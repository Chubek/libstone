"""Exercise the actual CLI and independent PDF, PS and ZIP readers."""
import pathlib
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
import zipfile

latex, quoinps = (str(pathlib.Path(x).resolve()) for x in sys.argv[1:])
source = r"""
\usepackage{amsmath}
\title{Mathematical typography}
\maketitle
See \eqref{eq:first} and \eqref{eq:last}.
\begin{equation}
\left(\dfrac{a}{b}+\sqrt[\alpha+1]{x}\right)^2\label{eq:first}
\end{equation}
$\mathbb{R},\mathcal{F},\mathbf{A},\widehat{abcdef},\vec{xy},
\mathchoice{D}{T}{S}{SS},\mathrm{d}x$.
\begin{align}
\sum_{k=1}^n k &= \frac{n(n+1)}{2} \notag \\
A &= \begin{pmatrix}1&2\\3&4\end{pmatrix} \label{eq:last}
\end{align}
$\begin{cases}x&x>0\\-x&x<0\end{cases}$.
\begin{gather*} x=1\\y=2\end{gather*}
""".encode()
ns = {"m":"http://www.w3.org/1998/Math/MathML", "h":"http://www.w3.org/1999/xhtml"}

def run(*args, data=source, ok=True):
    p = subprocess.run(args, input=data, capture_output=True, timeout=30)
    assert (p.returncode == 0) == ok, (args, p.stderr)
    return p.stdout

with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    outputs = {fmt:run(latex,"-f",fmt,"-") for fmt in ("pdf","ps","mathml","xhtml","epub","text")}
    direct = ET.fromstring(outputs["mathml"])
    assert direct.findall(".//m:mroot",ns)
    assert direct.findall(".//m:mtable",ns)
    assert direct.findall(".//m:munderover",ns)
    assert direct.findall(".//m:mover",ns)
    assert "ℝ" in outputs["mathml"].decode()
    assert b"%%QuoinMath: 2" in outputs["ps"]
    assert run(quoinps,"--mathml",data=outputs["ps"]) == outputs["mathml"]
    xhtml = ET.fromstring(outputs["xhtml"])
    for key in ("eq:first","eq:last"):
        assert xhtml.find(f".//h:span[@id='{key}']",ns) is not None
        assert xhtml.find(f".//h:a[@href='#{key}']",ns) is not None
    assert b"(1)" in outputs["text"] and b"(2)" in outputs["text"]
    book = root/"test.epub";book.write_bytes(outputs["epub"])
    with zipfile.ZipFile(book) as z:
        assert z.testzip() is None
        assert z.read("EPUB/document.xhtml")==outputs["xhtml"]
    pdf = root/"test.pdf";pdf.write_bytes(outputs["pdf"])
    ps = root/"test.ps";ps.write_bytes(outputs["ps"])
    assert b"/ActualText" in outputs["pdf"] and b"/StructTreeRoot" in outputs["pdf"]
    if shutil.which("pdftotext"):
        extracted = subprocess.check_output(["pdftotext",str(pdf),"-"]).decode()
        assert "Mathematical typography" in " ".join(extracted.split())
        assert "ℝ" in extracted
    if shutil.which("gs"):
        subprocess.run(["gs","-q","-dSAFER","-dBATCH","-dNOPAUSE","-sDEVICE=nullpage",str(ps)],check=True,timeout=30)
    # DVI cannot encode OpenType glyph IDs, and must not silently drop them.
    run(latex,"-f","dvi","-",data=b"$x^2$",ok=False)
    assert run(latex,"-f","dvi","-",data=b"ASCII text").startswith(b"\xf7\x02")
print("mathematical publishing tests passed")
