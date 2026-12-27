# ldif — LDAP Data Interchange Format content records

`MULIB_IMPL_LDIF`, with `MULIB_IMPL_BASE64` and `MULIB_IMPL_STRBUF`, provides a
length-delimited RFC 2849 content-record profile. Accepts optional `version: 1`,
blank-separated records with `dn` first, plain ASCII values, folded physical
lines (continuation starts with one space), comments, CRLF/LF, strict padded
base64 and repeated attributes. Record indexes start at zero. Attribute names
and binary values are borrowed only during callbacks. Callback failure aborts;
prior events are not rolled back. Input size capped at 16 MiB. No URL fetches,
LDAP change/control records, external network interactions, attribute schema,
DN normalization or LDAP transaction semantics. `mulib_ldif_write_field`
produces one malloc-owned line, using base64 when bytes cannot safely be emitted
as plain text. The caller supplies `dn` fields, record separators and optional
version header. Test: `tests/test-data-exchange-text.c`.
