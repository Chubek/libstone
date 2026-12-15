"""XSEM — eXtensible Semantic Analyzer: attribute evaluation across extension boundaries.

Models Polyglot's semantic analysis delegation where each extension contributes
semantic checks (def-before-use, escape analysis, reachability) for its own AST
nodes, and XSEM dispatches to the owning extension. Supports inter-extension
attribute propagation when extensions introduce cross-cutting constructs.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.extcc.xsem",
    category="extcc",
    stage="middle",
    operations=(
        "register_semantic_rule",
        "dispatch_extension_check",
        "propagate_attributes",
        "build_symbol_table",
        "check_def_before_use",
        "check_reachability",
        "analyze_side_effects",
        "emit_semantic_diagnostics",
    ),
    input_types=("extensible_ast", "extension_rules", "base_symbol_table"),
    output_types=("semantic_report", "decorated_ast", "symbol_table"),
    description=__doc__,
    metadata={
        "bridge": {
            "upstream_target": "domainlet.langsys.extcc.xtr",
            "downstream_consumer": "domainlet.langsys.extcc.xweave",
            "patchable_to_arch": False,
        },
        "references": {
            "polyglot_semantics": "Nystrom (2004) — Polyglot semantic analysis",
            "attribute_grammars": "Kastens (1980) — Ordered Attribute Grammars",
        },
    },
)

ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
