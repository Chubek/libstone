#!/bin/sh
set -eu
root=$PWD
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
mkdir tools empty
for tool in cp mktemp rm; do
    ln -s "$(command -v "$tool")" "tools/$tool"
done

cat >demo.tex <<'EOF'
\documentclass{article}
\usepackage{amsmath}
\begin{document}
\protected\def\testmarker{native}
\edef\protectedresult{\testmarker}
\def\protectedexpected{\testmarker}
\ifx\protectedresult\protectedexpected\else\errmessage{e-TeX protection failed}\fi
\edef\expression{\expanded{\number\numexpr2+3*4\relax}}
\def\expectedexpression{14}
\ifx\expression\expectedexpression\else\errmessage{e-TeX expression failed}\fi
\ifcsname testmarker\endcsname\else\errmessage{e-TeX name test failed}\fi
First page: \testmarker.
\[\frac{x}{y}=z\]
\newpage
Second page.
\end{document}
EOF
PATH="$work/tools" "$root/latex" demo.tex >run.log 2>&1 || { cat run.log >&2; exit 1; }
grep -q '^%!PS-Adobe' demo.ps
test "$(grep -c '^%%Page:' demo.ps)" = 2
test ! -e demo.dvi
grep -q 'entering extended mode' run.log
gs -q -dBATCH -dNOPAUSE -sDEVICE=nullpage demo.ps
if [ -n "${QUOIN_PS-}" ]; then
    PATH="$work/empty" "$QUOIN_PS" --pdf <demo.ps >demo.pdf
    test "$(gs -q -dNODISPLAY --permit-file-read=demo.pdf \
        -c '(demo.pdf) (r) file runpdfbegin pdfpagecount = quit')" = 2
    gs -q -dBATCH -dNOPAUSE -sDEVICE=nullpage demo.pdf
fi

cp demo.ps original.ps

cat >demo.tex <<'EOF'
\documentclass{article}
\begin{document}
\UndefinedExampleCommand
\end{document}
EOF
if PATH="$work/tools" "$root/latex" demo.tex >failure.log 2>&1; then
    echo "Expected LaTeX to fail for an undefined command" >&2
    exit 1
fi
cmp original.ps demo.ps
test ! -e demo.dvi

printf '\367\002\000' >driver-input.dvi
if PATH="$work/empty" \
    "$root/latex-postscript" driver-input.dvi demo.ps >failure.log 2>&1; then
    echo "Expected conversion to reject a truncated DVI" >&2
    exit 1
fi
grep -q 'truncated DVI' failure.log
cmp original.ps demo.ps
test -z "$(find . -name 'demo.ps.*' -print)"
echo "LaTeX PostScript, compilation failure, and conversion failure tests passed."
