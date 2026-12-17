from __future__ import annotations
from domainlet.bekern._extra import build

KERNEL = build("bekern.layout.hot_cold", "layout", "analysis", "BEKERN layout kernel: hot cold.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

