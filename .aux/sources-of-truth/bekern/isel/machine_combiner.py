from __future__ import annotations
from domainlet.bekern._extra import build

KERNEL = build("bekern.isel.machine_combiner", "isel", "analysis", "BEKERN isel kernel: machine combiner.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

