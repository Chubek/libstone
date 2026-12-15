from __future__ import annotations
from domainlet.langsys._extra import build

KERNEL = build("langsys.validator.type_soundness", "validator", "analysis", "LANGSYS validator kernel: type soundness.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

