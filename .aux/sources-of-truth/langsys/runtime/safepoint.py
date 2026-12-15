from __future__ import annotations
from domainlet.langsys._extra import build

KERNEL = build("langsys.runtime.safepoint", "runtime", "analysis", "LANGSYS runtime kernel: safepoint.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

