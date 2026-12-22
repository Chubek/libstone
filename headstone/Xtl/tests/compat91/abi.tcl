if {[package require xtl::reference-runtime] ne "1.0"} {error "reference initialization failed"}
load [lindex $argv 0] Xtl91abi
if {[package require xtl91abi] ne "1.0"} {error "stub extension failed"}
oo::class create C {
    variable v
    constructor {x} {set v $x}
    method get {} {return $v}
}
set instance [C new 42]
if {![xtl91_isclass C] || [xtl91_isclass $instance] || [$instance get] != 42} {
    error "TclOO stub dispatch failed"
}
oo::define C method get {} {return 77}
if {[$instance get]!=77} {error "TclOO redefinition failed"}
$instance destroy
C destroy
puts "Tcl 9.1/TclOO binary stubs passed"
