from __future__ import annotations
from domainlet.bekern._extra import build

KERNEL = build("bekern.isel.cost_model", "isel", "analysis", "BEKERN isel kernel: cost model.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

