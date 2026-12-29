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
$a\overset{2}{=}b\underset{3}{\le}c\stackrel{4}{\rightarrow}d$.
\begin{gather*} x=1\\y=2\end{gather*}
""".encode()
scoped_source = r"""
\usepackage{amsmath}
\numberwithin{equation}{subsection}
\begin{document}
See \eqref{eq:row}, \ref{eq:manual}, and \eqref{eq:next}.
\begin{equation} p=0\end{equation}
\section{First}
\subsection{One}
\begin{equation} a=1\label{eq:first}\end{equation}
\subsubsection{Nested heading}
\begin{align}
b &= 2 \notag \\
c &= 3 \tag{M\&N}\label{eq:manual} \\
d &= 4 \label{eq:row}\label{eq:alias}
\end{align}
\[e=5\tag{E}\label{eq:display}\]
\subsection{Two}
\begin{equation} f=6\label{eq:next}\end{equation}
\section{Second}
\begin{equation} g=7\end{equation}
See \eqref{eq:first}, \eqref{eq:alias}, and \eqref{eq:display}.
\end{document}
""".encode()
ns = {"m":"http://www.w3.org/1998/Math/MathML", "h":"http://www.w3.org/1999/xhtml"}

def run(*args, data=source, ok=True, diagnostic=None):
    p = subprocess.run(args, input=data, capture_output=True, timeout=30)
    assert (p.returncode == 0) == ok, (args, p.stderr)
    if diagnostic:
        assert diagnostic in p.stderr, (args, p.stderr)
    return p.stdout

with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    outputs = {fmt:run(latex,"-f",fmt,"-") for fmt in ("pdf","ps","mathml","xhtml","epub","text")}
    direct = ET.fromstring(outputs["mathml"])
    assert direct.findall(".//m:mroot",ns)
    assert direct.findall(".//m:mtable",ns)
    assert direct.findall(".//m:munderover",ns)
    assert direct.findall(".//m:mover[@accent='false']",ns)
    assert direct.findall(".//m:munder[@accentunder='false']",ns)
    assert "ℝ" in outputs["mathml"].decode()
    assert b"%%QuoinMath: 2" in outputs["ps"]
    assert b"%%QuoinMath: 3" in outputs["ps"]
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

    scoped = {fmt:run(latex,"-f",fmt,"-",data=scoped_source)
              for fmt in ("pdf","ps","mathml","html","xhtml")}
    expected_numbers = ["(0.0.1)","(1.1.1)","(M&N)","(1.1.2)","(E)","(1.2.1)","(2.0.1)"]
    mathml = ET.fromstring(scoped["mathml"])
    assert [value.text for value in mathml.findall(".//m:mtext",ns)] == expected_numbers
    assert run(quoinps,"--mathml",data=scoped["ps"]) == scoped["mathml"]
    for fmt, prefix in (("html",""),("xhtml","h:")):
        web = ET.fromstring(scoped[fmt])
        assert [value.text for value in web.findall(".//m:mtext",ns)] == expected_numbers
        references = {"eq:first":"(1.1.1)", "eq:manual":"M&N", "eq:row":"(1.1.2)",
                      "eq:alias":"(1.1.2)", "eq:display":"(E)", "eq:next":"(1.2.1)"}
        for key, value in references.items():
            assert len(web.findall(f".//*[@id='{key}']",ns)) == 1
            assert web.findtext(f".//{prefix}a[@href='#{key}']",namespaces=ns) == value
    assert b"/S /Formula" in scoped["pdf"]
    assert (b"/ActualText <FEFF" +
            "a=1 (1.1.1)".encode("utf-16-be").hex().upper().encode() + b">") in scoped["pdf"]
    if shutil.which("pdftotext"):
        pdf.write_bytes(scoped["pdf"])
        extracted = subprocess.check_output(["pdftotext",str(pdf),"-"]).decode()
        assert all(number in extracted for number in expected_numbers)

    # Historical QuoinMath/1 record for $x^2$, independent of the current writer.
    legacy = (b"%!PS-Adobe-3.0\n%%QuoinMath: 1\n"
              b"%%QuoinMathData: 000000000000000000010900000000000000020100000001780000000002000000013200000000\n"
              b"%%QuoinMathEnd\n")
    assert run(quoinps,"--mathml",data=legacy) == run(latex,"-f","mathml","-",data=b"$x^2$")

    for invalid, diagnostic in (
        (rb"\numberwithin{figure}{section}", b"document-level equation counter"),
        (rb"\numberwithin{equation}{chapter}", b"requires section"),
        (rb"\numberwithin{equation}{section}\numberwithin{equation}{subsection}", b"declared once"),
        (rb"\begin{equation}x\end{equation}\numberwithin{equation}{section}", b"before automatic"),
        (rb"$x\numberwithin{equation}{section}$", b"inside math"),
        (rb"\section{Title}$x\label{bad}$", b"equation labels require a numbered display"),
        (rb"\[x\label{bad}\]", b"label on unnumbered equation"),
        (rb"\[x\tag{A}\notag\]", b"equation tag conflicts with notag"),
    ):
        run(latex,"-f","text","-",data=invalid,ok=False,diagnostic=diagnostic)
print("mathematical publishing tests passed")
