from __future__ import annotations
from domainlet.langsys._extra import build

KERNEL = build("langsys.optimization.loop_peeling", "optimization", "analysis", "LANGSYS optimization kernel: loop peeling.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

