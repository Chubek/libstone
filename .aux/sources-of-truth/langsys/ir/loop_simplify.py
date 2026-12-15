from __future__ import annotations
from domainlet.langsys._extra import build

KERNEL = build("langsys.ir.loop_simplify", "ir", "analysis", "LANGSYS ir kernel: loop simplify.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

