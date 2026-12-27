# Language readers and embedded DSLs

Shiba30's profile SDK separates reading/preparation from syntax parsing.
A language may supply byte-preserving validation, a named preparation
provider via SH_PREPARE, or a full SH_LANGUAGE callback.

Preparation providers receive original source and file name and may
publish only independently checked byte-identical physical mappings.
A source-changing reader without a physical map must use a separate
prepared snapshot rather than fabricate edit offsets. A parser consumes
prepared bytes, builds language-defined AST/CST nodes with prepared spans,
and returns a tree for the selected semantic service.

A delimited embedded DSL may be handled by the token-tree preparation
provider (source expansion), an ATX grammar with a typed AST builder,
or a parser service calling Tria/ASDL or an external NeoTMG/Aurocks
provider. The chosen adapter owns its syntax and semantics.
