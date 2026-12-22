proc eq {got expected} {
    if {$got ne $expected} {error "expected <$expected>, got <$got>"}
}
proc rejects {script pattern} {
    if {![catch {uplevel 1 $script} why]} {error "expected failure: $script"}
    if {![string match $pattern $why]} {error "unexpected error: $why"}
}
eq [package require xtl::protocol] 1.0
alias proto ::meta::protocol
alias p proto
eq [alias -resolve p::abnf::parse] ::meta::protocol::abnf::parse
namespace eval ::alias_target {}
alias late ::alias_target
proc ::alias_target::hello {x} {return "hello $x"}
eq [late::hello world] {hello world}
alias chain late
eq [chain::hello world] {hello world}
rejects {alias late chain} {*cycle*}
eq [late::hello world] {hello world}
alias root_alias ::
eq [root_alias::alias_target::hello root] {hello root}
alias -delete root_alias
namespace eval ::scope {
    alias local ::alias_target
    eq [local::hello x] {hello x}
}
rejects {local::hello x} {*invalid command name*}
namespace delete ::scope
namespace eval ::scope {}
rejects {::scope::local::hello x} {*invalid command name*}
alias -delete chain
rejects {chain::hello x} {*invalid command name*}

set grammar {
    request = method SP target SP %s"HTTP/1.1" CRLF *(header CRLF) CRLF
    method = "GET" / "POST"
    target = "/" *VCHAR
    header = 1*ALPHA ":" *WSP *VCHAR
}
protocol MiniHTTP {
    proto::set_transport this::transport_handler
    proto::set_envelope proto::abnf::text this::envelope_handler
    proto::set_grammar request $::grammar
    proto::set_response proto::packet::ascii this::response_handler

    proc transport_handler {request} {
        return "GET /abc HTTP/1.1\r\nHost: local\r\n\r\n$request"
    }
    proc envelope_handler {parsed} {
        return [dict get $parsed payload]
    }
    proc response_handler {body} {
        return "response:$body"
    }
}
set request "GET /abc HTTP/1.1\r\nHost: local\r\n\r\npayload"
set parsed [MiniHTTP parse $request]
eq [dict get $parsed payload] payload
eq [dict get $parsed consumed] 34
eq [dict get [dict get $parsed captures] method] {{0 3}}
eq [MiniHTTP receive $request] response:payload
eq [MiniHTTP exchange abc] response:abc
eq [dict get [MiniHTTP describe] envelope-mode] text
eq [dict get [MiniHTTP describe] transport] ::MiniHTTP::transport_handler
rejects {MiniHTTP parse "GET / HTTP/1.0\r\n\r\n"} {*does not match*}
rejects {proto::set_transport echo} {*only valid*}
rejects {protocol Broken {proto::set_transport x}} {*missing metadata*}
rejects {protocol MiniHTTP {}} {*already exists*}
rejects {protocol BadGrammar {
    proto::set_transport x
    proto::set_envelope text root {root = nonexistent} y
    proto::set_response ascii z
}} {*undefined rule*}
rejects {BadGrammar parse x} {*invalid command name*}

protocol BinaryPacket {
    proto::set_transport this::transport
    proto::set_envolope proto::abnf::binay frame {
        frame = %x00.FF %b00000001 %d128-255 2OCTET
    } this::decode
    proto::set_response proto::packet::binary this::encode
    proc transport {request} {return $request}
    proc decode {parsed} {return [dict get $parsed payload]}
    proc encode {payload} {return $payload}
}
set bytes [binary format H* 00ff018000aa00feff]
set parsed [BinaryPacket parse $bytes]
eq [binary encode hex [dict get $parsed envelope]] 00ff018000aa
eq [binary encode hex [dict get $parsed payload]] 00feff
eq [binary encode hex [BinaryPacket receive $bytes]] 00feff
eq [binary encode hex [BinaryPacket exchange $bytes]] 00feff
eq [dict get $parsed consumed] 6
rejects {BinaryPacket parse [binary format H* 00fe]} {*does not match*}
protocol AsciiPacket {
    proto::set_transport this::transport
    proto::set_envelope text root {root = "a"} {this::decode prefix}
    proto::set_response ascii this::respond
    proc transport {request} {return $request}
    proc decode {prefix parsed} {return "$prefix:[dict get $parsed payload]"}
    proc respond {data} {return $data}
}
eq [AsciiPacket receive {a; [error INJECTED]}] {prefix:; [error INJECTED]}
rejects {AsciiPacket receive aé} {*not ASCII*}


# Ambiguous alternatives must not commit to a short alternative.
eq [dict get [p::abnf::parse {root = ("a" / "ab") "c"} root abc] consumed] 3
eq [dict get [p::abnf::parse {root = "a" / "ab"} root abzzz text prefix] consumed] 2
rejects {p::abnf::parse {root = "a"} root ab} {*does not match*}
eq [dict get [p::abnf::parse {root = root "a" / "a"} root aaaa] consumed] 4
eq [dict get [p::abnf::parse {root = [root] "a" / ""} root aaa] consumed] 3
eq [dict get [p::abnf::parse {root = *["a"]} root aaa] consumed] 3
eq [p::abnf::validate {root = 2*4DIGIT [ %s"!" ]} root] 1
eq [dict get [p::abnf::parse {root = 2*4DIGIT [ %s"!" ]} root 1234!] consumed] 5
rejects {p::abnf::parse {root = 2*4DIGIT} root 12345} {*does not match*}
eq [dict get [p::abnf::parse {root = %i"foo"
    root =/ %s"BAR" ; comment
    } ROOT FOO] consumed] 3
eq [dict get [p::abnf::parse {root = "a"
      / "b"} root b] consumed] 1
rejects {p::abnf::parse {root = %s"ABC"} root abc} {*does not match*}
rejects {p::abnf::validate {root = missing} root} {*undefined rule*}
rejects {p::abnf::validate {root = %x100} root} {*numeric value exceeds*}
rejects {p::abnf::validate {root = 4*2DIGIT} root} {*minimum exceeds*}
rejects {p::abnf::validate {root = <external>} root} {*prose values*}
rejects {p::abnf::validate {root =/ "a"} root} {*no base definition*}

# Callback deletion is safe; callbacks receive objects, not source strings.
protocol DeleteSelf {
    proto::set_transport this::transport
    proto::set_envelope text root {root = "a"} this::decode
    proto::set_response ascii this::respond
    proc transport {request} {return $request}
    proc decode {parsed} {rename ::DeleteSelf {}; return [dict get $parsed payload]}
    proc respond {data} {return $data}
}
eq [DeleteSelf receive {a; error INJECTED}] {; error INJECTED}
rejects {DeleteSelf parse a} {*invalid command name*}
puts "protocol tests passed"
