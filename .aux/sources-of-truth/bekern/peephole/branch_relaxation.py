from __future__ import annotations
from domainlet.bekern._extra import build

KERNEL = build("bekern.peephole.branch_relaxation", "peephole", "analysis", "BEKERN peephole kernel: branch relaxation.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

