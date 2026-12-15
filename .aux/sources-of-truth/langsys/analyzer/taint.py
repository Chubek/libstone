from __future__ import annotations
from domainlet.langsys._extra import build

KERNEL = build("langsys.analyzer.taint", "analyzer", "analysis", "LANGSYS analyzer kernel: taint.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

