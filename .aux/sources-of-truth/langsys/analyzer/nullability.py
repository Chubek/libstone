from __future__ import annotations
from domainlet.langsys._extra import build

KERNEL = build("langsys.analyzer.nullability", "analyzer", "analysis", "LANGSYS analyzer kernel: nullability.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

