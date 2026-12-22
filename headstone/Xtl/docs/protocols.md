# Xtl wire protocols (xtl::protocol 1.0)

The built-in protocol extension uses `firestone/libmeta/Protocol.hpp`,
`MetaClass.hpp` and `MetaObject.hpp` to validate and reflect protocol
descriptors. The executable envelope recognizer is a separate, byte-oriented
ABNF grammar engine. It is not a socket implementation: a transport handler
can use Xtl channels, sockets, a test fixture, or any other transport.

## MiniHTTP

```tcl
package require xtl::protocol
alias proto ::meta::protocol

protocol MiniHTTP {
    proto::set_transport this::transport_handler
    proto::set_envelope proto::abnf::text this::envelope_handler
    proto::set_grammar request {
        request = method SP target SP %s"HTTP/1.1" CRLF *(header CRLF) CRLF
        method = "GET" / "POST"
        target = "/" *VCHAR
        header = 1*ALPHA ":" *WSP *VCHAR
    }
    proto::set_response proto::packet::ascii this::response_handler

    proc transport_handler {request} {
        # Replace this fixture with a transport implementation.
        return "GET / HTTP/1.1\r\nHost: local\r\n\r\n$request"
    }
    proc envelope_handler {parsed} {
        return [dict get $parsed payload]
    }
    proc response_handler {body} {
        return "HTTP/1.1 200 OK\r\nContent-Length: [string length $body]\r\n\r\n$body"
    }
}

puts [MiniHTTP exchange hello]
```

This is a minimal demonstration grammar, not a fully compliant HTTP
implementation. Tcl requires the opening body brace on the command's line,
or a backslash-newline before it.

## Definitions and aliases

- `alias name target` installs a late-bound command or namespace prefix alias.
  It is scoped to the declaring namespace, and its target is resolved relative
  to that namespace unless absolute. Real commands take precedence. Alias
  chains, namespace-qualified aliases, and commands added later to a target
  work; cycles are rejected or bounded during resolution. It does not alias
  variables or modify namespace names.
- `alias -resolve name` returns the expanded name, or the original name if
  no alias matches; `alias -delete name` removes the specified local alias.
- `protocol name { body }` executes the definition body in a namespace of
  the same name and registers a command only after validation. The name
  must not already designate a command. `this::` is a namespace alias for
  the definition, and setters also resolve handler references with this prefix.
  Script side effects of the definition body, including namespace/procedure
  creation, are not rolled back when validation fails.
- `proto::set_transport handler`
- `proto::set_envelope mode handler`
- `proto::set_grammar start-rule grammar`
- Alternatively, combine the preceding two: `proto::set_envelope mode start-rule grammar handler`.
- `proto::set_response mode handler`

The libmeta contract requires transport, envelope mode and handler, grammar
and start rule, and response mode and handler. A field may only be set once.
Handlers are Tcl command prefixes (lists), not interpolated script fragments.
A relative handler command is rooted in the protocol namespace; use absolute
names for external commands. Commands may be defined later, but must exist
when invoked. The example's spellings `set_envolope` and `abnf::binay` are
accepted as compatibility aliases; prefer `set_envelope` and `abnf::binary`.

Envelope modes are `proto::abnf::text` (UTF-8 string bytes),
`proto::abnf::binary` (Tcl byte array); response modes are
`proto::packet::ascii` (rejects non-ASCII), `proto::packet::text` and
`proto::packet::binary`. Short names can also be used. Protocols compile
their ABNF once during definition.

## Runtime operations

| Operation | Meaning |
| --- | --- |
| `MiniHTTP describe` | Return the libmeta-reflected descriptor as a dict. |
| `MiniHTTP parse bytes` | Recognize the longest accepted envelope prefix; return parse data without invoking handlers. |
| `MiniHTTP receive bytes` | Parse input, call envelope handler, call response handler, return formatted response. |
| `MiniHTTP exchange request` | Call transport handler with request; parse its returned bytes, call envelope and response handlers, return formatted response. |

The transport handler takes one request object and returns incoming wire data.
The envelope handler takes one parse dict and returns a semantic object.
The response handler takes that object and returns wire data. There is no
implicit write-back to a channel; the caller/transport owns I/O, timeouts,
framing across reads, and connection lifecycle. Errors propagate as Tcl errors.

The parse dict contains `consumed` (byte length), `envelope` (matched
prefix), `payload` (remaining input), and `captures` (dict from
case-folded named rule to a list of `{offset length}` byte spans).
Repeated rules produce repeated spans. Ambiguity resolves to one stable
derivation of the longest matching prefix, not every possible parse tree.
Text offsets are UTF-8 byte positions, not character positions; use binary
mode for arbitrary octets. No additional encoding conversion is performed.

## Binary envelope

```tcl
protocol Frame {
    proto::set_transport this::transport
    proto::set_envelope proto::abnf::binary frame {
        frame = %x00.FF %b00000001 %d128-255 2OCTET
    } this::decode
    proto::set_response proto::packet::binary this::encode
    proc transport {request} {return $request}
    proc decode {parsed} {return [dict get $parsed payload]}
    proc encode {data} {return $data}
}

set bytes [binary format H* 00ff018000aa00feff]
binary encode hex [Frame receive $bytes]
# 00feff
```

## Standalone ABNF

```tcl
proto::abnf::validate {token = 1*ALPHA} token
proto::abnf::parse {token = 1*ALPHA} token abc text full
proto::abnf::parse {token = 1*ALPHA} token abc123 text prefix
```

`validate` compiles the grammar and returns 1 or a diagnostic.
`parse grammar start bytes ?mode? ?full|prefix?` defaults to text and full
matching; it returns the same parse dict or an error. Syntax supports:

- RFC 5234 rules, comments, folded lines, case-insensitive rule references,
  incremental alternatives (`=/`), concatenation, alternatives, groups,
  optional groups, exact/ranged/unbounded repetitions.
- RFC 7405 `%s"literal"` and `%i"literal"`; ordinary quoted strings are
  ASCII case-insensitive; empty quoted strings are accepted.
- Binary, decimal and hexadecimal numeric values, ranges and dotted sequences
  in the byte domain 0–255.
- All RFC 5234 core rules, predeclared and reserved.
- Left and right recursion, nullable rules and ambiguous alternatives through
  Earley chart recognition.

References: [RFC 5234](https://www.rfc-editor.org/rfc/rfc5234),
[RFC 7405](https://www.rfc-editor.org/rfc/rfc7405).

The implementation deliberately permits indentation of rule definitions within
Tcl braced strings. Prose values (`<...>`) are rejected because no executable
recognizer is supplied. Grammar size (64 KiB), envelope size (64 KiB), group
depth (128), explicit repetition bounds (4096), chart items (250,000),
and work (3 million insert/traversal steps) are bounded; pathological inputs can
hit these limits earlier. An envelope may have an arbitrarily larger payload
subject to Xtl's value limits. This API parses an already assembled input, not
incremental streams, and does not by itself implement TLS, socket framing,
length-dependent semantic constraints, or a full HTTP stack.
