# Embedded by CMake. Target-specific relocations are resolved by ObjChain.
namespace eval obj {
    proc target {triple {flags 0}} { __objchain target $triple $flags }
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
    proc loc {path line {column 0}} { __objchain loc $path $line $column }
    proc symbol {name {binding global} {kind notype} {size 0}} {
        set bind [dict get {local 0 global 1 weak 2} $binding]
        set type [dict get {notype 0 object 1 function 2} $kind]
        __objchain symbol $name $bind $type $size
    }
    proc import {name {binding global}} {
        __objchain extern $name [dict get {global 1 weak 2} $binding]
    }
    proc reloc {offset kind symbol {addend 0}} {
        __objchain reloc $offset $kind $symbol $addend
    }
}

namespace eval link {
    proc mode {kind} { __objchain_link mode $kind }
    proc input {path} { __objchain_link input $path }
    proc entry {symbol} { __objchain_link entry $symbol }
    proc library {name} { __objchain_link library $name }
    proc search-dir {path} { __objchain_link search-dir $path }
}
