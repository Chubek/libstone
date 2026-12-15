"""Interp kernel: value tagging.

Tagged runtime values: small-value immediate tagging, pointer
tagging, and tag checks before untagging in arithmetic opcodes.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.value_tagging",
    category="interp",
    stage="runtime",
    operations=("tag_immediate", "tag_pointer", "check_tag", "untag_value"),
    input_types=("runtime_value",),
    output_types=("tagged_value",),
    description="Tagged runtime values: small-value immediate tagging, pointer tagging, and tag checks before untagging in arithmetic opcodes.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
