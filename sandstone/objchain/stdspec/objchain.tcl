# ObjChain stdspec v1. This file is embedded verbatim by CMake.
namespace eval obj {
    proc target {triple} { __objchain target $triple }
    proc section {name kind flags alignment} {
        set type [dict get {progbits 1 nobits 8} $kind]
        set bits 0
        foreach flag $flags {
            set bits [expr {$bits | [dict get {write 1 alloc 2 exec 4} $flag]}]
        }
        __objchain section $name $type $bits $alignment
    }
    proc bytes {hex} { __objchain bytes $hex }
    proc zero {count} { __objchain zero $count }
    proc symbol {name {binding global} {kind notype} {size 0}} {
        set bind [dict get {local 0 global 1 weak 2} $binding]
        set type [dict get {notype 0 object 1 function 2} $kind]
        __objchain symbol $name $bind $type $size
    }
    proc import {name {binding global}} {
        __objchain extern $name [dict get {global 1 weak 2} $binding]
    }
    proc reloc {offset kind symbol {addend 0}} {
        set relocations {NONE 0 ABS64 1 PC32 2 PLT32 4 ABS32 10 ABS32S 11 PC64 24}
        __objchain reloc $offset [dict get $relocations $kind] $symbol $addend
    }
}

namespace eval link {
    proc mode {kind} { __objchain_link mode $kind }
    proc input {path} { __objchain_link input $path }
    proc entry {symbol} { __objchain_link entry $symbol }
}
