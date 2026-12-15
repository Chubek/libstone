from __future__ import annotations
from domainlet.langsys._extra import build

KERNEL = build("langsys.interp.instruction_trace", "interp", "analysis", "LANGSYS interp kernel: instruction trace.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

