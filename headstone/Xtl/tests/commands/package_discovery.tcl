set root [lindex $argv 0]
set auto_path [list [file join $root root]]
if {[package require rootpkg] ne "1.0"} {error "root package not found"}
if {[package provide childpkg] ne "2.0"} {error "child not found"}
if {[package require extrapkg] ne "3.0"} {error "added path not scanned"}
package unknown {}
set auto_path [list [file join $root extra]]
package forget extrapkg
if {![catch {package require extrapkg}]} {error "disabled handler was called"}
puts ok
