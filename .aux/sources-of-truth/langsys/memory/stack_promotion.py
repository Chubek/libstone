from __future__ import annotations
from domainlet.langsys._extra import build

KERNEL = build("langsys.memory.stack_promotion", "memory", "analysis", "LANGSYS memory kernel: stack promotion.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

