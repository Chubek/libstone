from __future__ import annotations
from domainlet.bekern._extra import build

KERNEL = build("bekern.isel.complex_patterns", "isel", "analysis", "BEKERN isel kernel: complex patterns.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

