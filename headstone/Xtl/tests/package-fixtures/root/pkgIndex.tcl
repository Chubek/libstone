package ifneeded rootpkg 1.0 [list source [file join $dir root.tcl]]
global auto_path
lappend auto_path [file join $dir .. extra]
