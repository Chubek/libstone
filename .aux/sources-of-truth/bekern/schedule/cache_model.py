from __future__ import annotations
from domainlet.bekern._extra import build

KERNEL = build("bekern.schedule.cache_model", "schedule", "analysis", "BEKERN schedule kernel: cache model.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

