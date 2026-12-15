"""XEXT — eXtensible Extension Manager: loads, validates, and manages compiler extensions.

Models the extension-lifecycle system that Polyglot and Xoc require: discovering
extension modules, loading their grammar/type/codegen contributions, checking
version compatibility, and resolving inter-extension dependencies. Acts as the
extension registry for the entire extensible compiler pipeline.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.extcc.xext",
    category="extcc",
    stage="frontend",
    operations=(
        "discover_extensions",
        "load_extension",
        "validate_extension",
        "resolve_dependencies",
        "activate_extension",
        "deactivate_extension",
        "reload_extension",
        "query_extension_capability",
    ),
    input_types=("extension_source", "extension_manifest", "dependency_graph"),
    output_types=("extension_registry", "load_report", "active_extensions"),
    description=__doc__,
    metadata={
        "bridge": {
            "upstream_target": None,
            "downstream_consumer": "domainlet.langsys.extcc.xphase",
            "patchable_to_arch": False,
        },
        "references": {
            "polyglot": "Nystrom, Clarkson, Myers (2003) — Polyglot extension lifecycle",
            "xoc_extension": "Cox, Chang, Mohanram, Rixner (2008) — Xoc extension loading",
        },
    },
)

ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
