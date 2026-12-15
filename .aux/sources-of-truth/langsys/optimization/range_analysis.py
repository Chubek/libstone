from __future__ import annotations
from domainlet.langsys._extra import build

KERNEL = build("langsys.optimization.range_analysis", "optimization", "analysis", "LANGSYS optimization kernel: range analysis.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

