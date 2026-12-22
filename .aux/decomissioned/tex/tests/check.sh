#!/bin/sh
set -eu
root=$PWD
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
cp "$root/examples/demo.tex" .
# Supply just the launcher’s ordinary shell utilities.
mkdir tools empty
for tool in mktemp mv readlink rm; do
    ln -s "$(command -v "$tool")" "tools/$tool"
done
unset TEXINPUTS TEXFONTS TEXFORMATS TEX82OUTLINES
PATH="$work/tools" "$root/plain" demo.tex >run.log
test -s plain.fmt
test ! -e plain.ps
test ! -e demo.dvi
grep -q '^%!PS-Adobe' demo.ps
test "$(grep -c '^%%Page:' demo.ps)" = 2
gs -q -dBATCH -dNOPAUSE -sDEVICE=nullpage demo.ps
if [ -n "${QUOIN_PS-}" ]; then
    PATH="$work/empty" "$QUOIN_PS" --pdf <demo.ps >demo.pdf
    test "$(gs -q -dNODISPLAY --permit-file-read=demo.pdf \
        -c '(demo.pdf) (r) file runpdfbegin pdfpagecount = quit')" = 2
    gs -q -dBATCH -dNOPAUSE -sDEVICE=nullpage demo.pdf
fi

cp demo.ps original.ps
PATH="$work/empty" "$root/tex82ps" -interaction=nonstopmode '&plain' demo.tex >direct.log
cmp original.ps demo.ps

# Fail after page layout has started; the previous PostScript must survive.
printf 'Text before an unsupported special.\\special{unsupported}\\bye\n' >demo.tex
if PATH="$work/empty" "$root/tex82ps" -interaction=nonstopmode '&plain' demo.tex >failure.log 2>&1; then
    exit 1
fi
grep -q 'unsupported DVI special: unsupported' failure.log
grep -q 'PostScript output failed' demo.log
cmp original.ps demo.ps
test -z "$(find . -name 'demo.ps.*' -print)"

cat >./-job.tex <<'EOF'
\read-1 to\answer
\immediate\write16{Answer: \answer}
\bye
EOF
printf 'terminal input\n' |
    "$root/plain" -interaction=scrollmode -- -job.tex >terminal.log
grep -q 'Answer: terminal input' terminal.log

mkdir chapter.v1
printf '\\immediate\\write16{Chapter opened}\\bye\r\n' >chapter.v1/input.tex
"$root/tex82ps" -interaction=nonstopmode '&plain.fmt' chapter.v1/input >format.log
grep -q 'Chapter opened' format.log

cat >manual.tex <<'EOF'
\special{papersize=10cm,8cm}
\font\manual=manfnt
\manual\char127\char0\char1
\nopagenumbers\bye
EOF
PATH="$work/tools" "$root/plain" manual.tex >manual.log
grep -Fq '<< /PageSize [283.46457 226.77165] >> setpagedevice' manual.ps
grep -q 'curveto' manual.ps
gs -q -dBATCH -dNOPAUSE -sDEVICE=nullpage manual.ps

echo "Plain TeX with isolated PATH, native PostScript, and failure preservation passed."
