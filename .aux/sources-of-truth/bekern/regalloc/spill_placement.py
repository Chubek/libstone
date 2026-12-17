from __future__ import annotations
from domainlet.bekern._extra import build

KERNEL = build("bekern.regalloc.spill_placement", "regalloc", "analysis", "BEKERN regalloc kernel: spill placement.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

