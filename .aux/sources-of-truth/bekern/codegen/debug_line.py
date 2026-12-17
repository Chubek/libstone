from __future__ import annotations
from domainlet.bekern._extra import build

KERNEL = build("bekern.codegen.debug_line", "codegen", "analysis", "BEKERN codegen kernel: debug line.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

