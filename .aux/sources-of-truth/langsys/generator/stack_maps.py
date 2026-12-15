from __future__ import annotations
from domainlet.langsys._extra import build

KERNEL = build("langsys.generator.stack_maps", "generator", "analysis", "LANGSYS generator kernel: stack maps.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

