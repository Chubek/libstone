# Smile binary JSON

[Header](../kernels/mulib-smile.h) · [Native binary test](../tests/test-exchange-binary-formats.c)

Header-only static inline C11 API; C++17 consumers can link the C dependency implementations. Define `MULIB_IMPL_BUFFER` and `MULIB_IMPL_UTF8` in one C translation unit. No external runtime dependencies.

`mulib_smile_document` validates one root with optional header/end marker. `mulib_smile_next` parses a complete item at a supplied cursor, with explicit raw-binary flag; `mulib_smile_key` consumes a standalone nonshared object key. Supports Smile 1.0 literal and nonshared UTF-8 key/value encodings, small and 32/64-bit ZigZag integers, binary32/64 IEEE bits, raw binary (header flag), nested arrays/objects and empty strings. Actual shared-name/string reference tokens, 7-bit binary encoding, and big integers/decimals are rejected. Header sharing bits alone are not errors if no references actually occur.

`mulib_smile_put_header`, `put_int`, `put_float`, `put_text` and `put_binary` produce the nonsharing profile and can be composed with literal/array/object marker bytes. Writers using raw binary must set the raw-binary flag, and callers should validate their complete document before transport. No JSON object uniqueness or canonicality claim.

[Wire specification](https://github.com/FasterXML/smile-format-specification/blob/master/smile-specification.md).

Testing: the native regression includes golden byte vectors, truncation checks, writers and malformed inputs. The optional [interop test](../tests/check-binary-exchange-interop.py) uses six independent upstream libraries.
