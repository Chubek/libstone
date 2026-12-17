from __future__ import annotations
from domainlet.bekern._extra import build

KERNEL = build("bekern.regalloc.coalescing_cost", "regalloc", "analysis", "BEKERN regalloc kernel: coalescing cost.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

