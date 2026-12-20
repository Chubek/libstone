load [file join [file dirname [info script]] typepress_tcl.so] Typepress
proc chapter {title body} {
    tp paragraph 24 $title
    tp arrow 0 5 240 5 24
    tp paragraph 13 $body
}
chapter "Stretch and shrink" "When the adjustment equals the available stretch, the badness is [tp badness 100 100]."
tp page
chapter "A second page" "The host can build its own vocabulary of document commands in Tcl."
tp write example.pdf
