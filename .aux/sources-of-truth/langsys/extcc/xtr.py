"""XTR — eXtensible Type Resolver: delegates type checking across extensions.

Each language extension defines typing rules for its own AST nodes. XTR
orchestrates dispatch to the owning extension and resolves cross-extension
type interactions through a delegation chain, modelled on Polyglot's type
system where extensions add type rules without modifying the base compiler.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.extcc.xtr",
    category="extcc",
    stage="middle",
    operations=(
        "register_type_rule",
        "resolve_type",
        "check_extension_types",
        "unify_cross_extension",
        "compute_subtype_rel",
        "infer_extension_vars",
        "emit_type_diagnostics",
    ),
    input_types=("extensible_ast", "type_env", "extension_type_rules"),
    output_types=("typed_ast", "type_constraints", "type_diagnostics"),
    description=__doc__,
    metadata={
        "bridge": {
            "upstream_target": "domainlet.langsys.extcc.xst",
            "downstream_consumer": "domainlet.langsys.extcc.xsem",
            "patchable_to_arch": False,
        },
        "references": {
            "polyglot_types": "Nystrom, Clarkson, Myers (2003) — Polyglot type system",
            "extensible_types": "Zenger, Odersky (2005) — Extensible Algebraic Datatypes with Defaults",
        },
    },
)

ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
