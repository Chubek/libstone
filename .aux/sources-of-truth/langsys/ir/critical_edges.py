from __future__ import annotations
from domainlet.langsys._extra import build

KERNEL = build("langsys.ir.critical_edges", "ir", "analysis", "LANGSYS ir kernel: critical edges.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

