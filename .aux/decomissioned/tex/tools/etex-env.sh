# Shared by the format builder and the LaTeX launcher. The caller supplies
# absolute quoin_tex and quoin_compiler directory names.
quoin_runtime=$quoin_compiler/runtime
quoin_metrics=$quoin_runtime/fonts/tfm/public
export TEXMFCNF="$quoin_tex/resources/etex"
export TEXINPUTS=".:${TEXINPUTS:+$TEXINPUTS:}$quoin_runtime/tex//:$quoin_tex/resources/knuth"
export TFMFONTS=".:${TFMFONTS:+$TFMFONTS:}${TEXFONTS:+$TEXFONTS:}$quoin_tex/resources/knuth:$quoin_metrics//"
export TEXFORMATS="$quoin_compiler"
export TEXFONTMAPS="$quoin_runtime/fonts/map//"

# The native DVI renderer uses literal directories and cannot expand //.
export TEXFONTS="${TEXFONTS:+$TEXFONTS:}$quoin_metrics/amsfonts/cmextra:$quoin_metrics/amsfonts/symbols:$quoin_metrics/amsfonts/euler:$quoin_metrics/latex-fonts"
quoin_outlines=$quoin_runtime/fonts/type1/public/amsfonts
export TEX82OUTLINES="${TEX82OUTLINES:+$TEX82OUTLINES:}$quoin_outlines/cmextra:$quoin_outlines/symbols:$quoin_outlines/euler"
