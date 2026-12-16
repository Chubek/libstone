"""ILKERN frontend kernel: import fekern rewrite rules as IL normalizers."""

from __future__ import annotations

from copy import deepcopy
from typing import Any, Mapping

from domainlet.fekern.rewrite.system import KERNEL as REWRITE_SYSTEM
from domainlet.fekern.rewrite.term_rewrite import KERNEL as TERM_REWRITE
from domainlet.ilkern._common import as_list, as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _rule_map(data: Mapping[str, Any]) -> dict[str, Any]:
    rules: dict[str, Any] = {}
    raw_rules = data.get("rules", data.get("rewrite_rules", {}))
    if isinstance(raw_rules, Mapping):
        return {str(key): value for key, value in raw_rules.items()}
    for raw in as_list(raw_rules):
        rule = as_mapping(raw)
        if "match" in rule and "replace" in rule:
            rules[str(rule["match"])] = rule["replace"]
    return rules


def _rewrite_value(value: Any, rules: Mapping[str, Any]) -> Any:
    if isinstance(value, str):
        return deepcopy(rules.get(value, value))
    if isinstance(value, Mapping):
        node = {str(key): _rewrite_value(item, rules) for key, item in value.items()}
        op = node.get("op") or node.get("kind")
        if isinstance(op, str) and op in rules:
            node["op" if "op" in node else "kind"] = deepcopy(rules[op])
        return node
    if isinstance(value, list):
        return [_rewrite_value(item, rules) for item in value]
    return deepcopy(value)


def _normalize_terms(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    request = as_mapping(data)
    rules = _rule_map(request)
    term = request.get("term", request.get("ast", request.get("module", request)))
    normalized = _rewrite_value(term, rules)
    return {"normalized": normalized, "rule_count": len(rules), "source_kernel": TERM_REWRITE.name}


def _project_rewrite_rules(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    request = as_mapping(data)
    rules = _rule_map(request)
    return {
        "rules": [{"match": match, "replace": replace} for match, replace in sorted(rules.items())],
        "rewrite_kernels": [TERM_REWRITE.advertisement, REWRITE_SYSTEM.advertisement],
    }


def _describe_rewrite_frontend(_data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {
        "term_rewrite": TERM_REWRITE.advertisement,
        "rewrite_system": REWRITE_SYSTEM.advertisement,
        "feeds": ["ilkern.rewrite.egraph_saturation", "ilkern.dialects.dialect_pattern_rewriter"],
    }


KERNEL = make_kernel(
    "ilkern.frontend.rewrite_import",
    category="frontend",
    stage="normalization",
    operations=("normalize_terms", "project_rewrite_rules", "describe_rewrite_frontend"),
    input_types=("ast", "term_dag", "rewrite_rules"),
    output_types=("normalized_ast", "rewrite_rules", "rewrite_contract"),
    description="Project fekern term/e-graph rewrite facilities into ILKERN normalization inputs.",
    metadata={"dependencies": ["domainlet.fekern.rewrite.term_rewrite", "domainlet.fekern.rewrite.system"]},
    executor=dispatched(
        {
            "normalize_terms": _normalize_terms,
            "project_rewrite_rules": _project_rewrite_rules,
            "describe_rewrite_frontend": _describe_rewrite_frontend,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
