"""ILKERN frontend kernel: import fekern lexical streams into IL metadata."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.fekern.parsing.lexer import LexicalGrammar, Lexer
from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _grammar(name: str) -> LexicalGrammar:
    key = name.lower().replace("-", "_")
    if key in {"c", "c_like", "clike", "domil"}:
        return LexicalGrammar.c_like()
    if key in {"python", "python_like", "pylike"}:
        return LexicalGrammar.python_like()
    return LexicalGrammar()


def _token_records(source: str, grammar: LexicalGrammar, keep_trivia: bool) -> dict[str, Any]:
    result = Lexer(source, grammar=grammar, keep_trivia=keep_trivia).scan()
    return {
        "tokens": [
            {
                "kind": token.kind.name,
                "text": token.text,
                "value": token.value,
                "pos": token.pos,
                "line": token.line,
                "col": token.col,
                "end_line": token.end_line,
                "end_col": token.end_col,
            }
            for token in result.tokens
        ],
        "diagnostics": [diagnostic.__dict__ for diagnostic in result.diagnostics],
    }


def _tokenize_source(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    request = as_mapping(data)
    source = str(request.get("source", payload.get("source", "")))
    grammar = _grammar(str(request.get("grammar", payload.get("grammar", "domil"))))
    keep_trivia = bool(request.get("keep_trivia", payload.get("keep_trivia", False)))
    records = _token_records(source, grammar, keep_trivia)
    return {"lexical_stream": records, "token_count": len(records["tokens"])}


def _summarize_tokens(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    request = as_mapping(data)
    if "tokens" in request:
        tokens = list(request.get("tokens", []))
        diagnostics = list(request.get("diagnostics", []))
    else:
        records = _tokenize_source(request, payload, {})
        stream = records["lexical_stream"]
        tokens = stream["tokens"]
        diagnostics = stream["diagnostics"]
    counts: dict[str, int] = {}
    for token in tokens:
        kind = str(as_mapping(token).get("kind", "UNKNOWN"))
        counts[kind] = counts.get(kind, 0) + 1
    return {"token_kinds": counts, "token_count": len(tokens), "diagnostic_count": len(diagnostics)}


def _describe_lexer(_data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {
        "source_kernel": "domainlet.fekern.parsing.lexer",
        "grammars": ["default", "c_like", "python_like", "domil"],
        "feeds": ["ilkern.frontend.ast_schema_import", "ilkern.lowering.ast_importer"],
    }


KERNEL = make_kernel(
    "ilkern.frontend.lexical_import",
    category="frontend",
    stage="lexing",
    operations=("tokenize_source", "summarize_tokens", "describe_lexer"),
    input_types=("source_text", "lexical_grammar"),
    output_types=("token_stream", "diagnostics", "lexical_summary"),
    description="Project fekern lexer output into ILKERN token-stream metadata.",
    metadata={"dependencies": ["domainlet.fekern.parsing.lexer"]},
    executor=dispatched(
        {
            "tokenize_source": _tokenize_source,
            "summarize_tokens": _summarize_tokens,
            "describe_lexer": _describe_lexer,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
