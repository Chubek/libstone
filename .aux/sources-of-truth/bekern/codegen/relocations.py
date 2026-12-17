from __future__ import annotations
from domainlet.bekern._extra import build

KERNEL = build("bekern.codegen.relocations", "codegen", "analysis", "BEKERN codegen kernel: relocations.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

