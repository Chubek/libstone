from __future__ import annotations
from domainlet.langsys._extra import build

KERNEL = build("langsys.transformer.jump_threading", "transformer", "analysis", "LANGSYS transformer kernel: jump threading.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

