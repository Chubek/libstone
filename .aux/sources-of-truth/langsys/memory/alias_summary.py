from __future__ import annotations
from domainlet.langsys._extra import build

KERNEL = build("langsys.memory.alias_summary", "memory", "analysis", "LANGSYS memory kernel: alias summary.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

