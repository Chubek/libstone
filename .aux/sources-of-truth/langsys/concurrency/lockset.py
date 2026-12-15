from __future__ import annotations
from domainlet.langsys._extra import build

KERNEL = build("langsys.concurrency.lockset", "concurrency", "analysis", "LANGSYS concurrency kernel: lockset.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

