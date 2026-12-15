from __future__ import annotations
from domainlet.langsys._extra import build

KERNEL = build("langsys.ffi.ownership_transfer", "ffi", "analysis", "LANGSYS ffi kernel: ownership transfer.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

