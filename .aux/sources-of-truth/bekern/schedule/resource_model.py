from __future__ import annotations
from domainlet.bekern._extra import build

KERNEL = build("bekern.schedule.resource_model", "schedule", "analysis", "BEKERN schedule kernel: resource model.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

