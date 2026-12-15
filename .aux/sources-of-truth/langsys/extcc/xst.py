"""XST — eXtensible Syntax Tree: an open-grammar AST that accepts extension nodes.

Models Polyglot's extensible AST where language extensions contribute new AST
node types through delegation rather than subclassing. Each extension declares
grammar productions and the AST morphs around them at extension-load time.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.extcc.xst",
    category="extcc",
    stage="frontend",
    operations=(
        "define_extension_node",
        "register_production",
        "compose_tree",
        "query_extension_nodes",
        "validate_extension_schema",
        "serialize_tree",
        "deserialize_tree",
        "rewrite_extension_subtree",
    ),
    input_types=("token_stream", "grammar_spec", "extension_manifest"),
    output_types=("extensible_ast", "ast_schema", "node_diagnostics"),
    description=__doc__,
    metadata={
        "bridge": {
            "upstream_target": "domainlet.fekern.parsing",
            "downstream_consumer": "domainlet.langsys.extcc.xsem",
            "patchable_to_arch": False,
        },
        "references": {
            "polyglot": "Nystrom, Clarkson, Myers (2003) — Polyglot: An Extensible Compiler Framework for Java",
            "xoc": "Cox, Chang, Mohanram, Rixner (2008) — Xoc: An Extension-Oriented Compiler",
        },
    },
)

ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
