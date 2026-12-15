"""XPG — eXtensible Parser Generator: composes grammars from independent extensions.

Models Xoc's extension-oriented parser where base grammars and extension grammars
are combined via grammar inheritance and attribute forwarding. New syntax forms
are injected at extension points declared by the host language.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.extcc.xpg",
    category="extcc",
    stage="frontend",
    operations=(
        "merge_grammars",
        "resolve_extension_point",
        "inject_production",
        "compute_first_follow",
        "build_parse_table",
        "detect_ambiguities",
        "rewrite_extension_parses",
        "generate_combinator",
    ),
    input_types=("base_grammar", "extension_grammars", "extension_points"),
    output_types=("composed_grammar", "parse_table", "ambiguity_report"),
    description=__doc__,
    metadata={
        "bridge": {
            "upstream_target": "domainlet.fekern.parsing",
            "downstream_consumer": "domainlet.langsys.extcc.xst",
            "patchable_to_arch": False,
        },
        "references": {
            "xoc": "Cox, Chang, Mohanram, Rixner (2008) — Xoc: An Extension-Oriented Compiler",
            "extensible_parsing": "Bravenboer, Visser (2004) — Concrete Syntax for Objects",
        },
    },
)

ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
