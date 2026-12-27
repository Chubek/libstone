# LanguageX example profile

This deliberately tiny language demonstrates that a new frontend can be
defined without C++ parser code, using the real Tria grammar provider
and an actual CCAMR Lua semantic model which publishes typed facts.

    shiba-front --manifest LanguageX.yaml example.txt
    shiba-front --manifest LanguageX.yaml --describe LanguageX

Its grammar accepts one assignment and the semantic model publishes
an integer type for number nodes. It is not a general-purpose language.

Request `--target graph` to run `lower.lua`, which returns a typed
operation list for the registered `language_x` MLVM dialect. The
adapter independently verifies SSA definitions, signatures, literal
range and effects and attaches source origins. It does not execute
assignment or generate code.
