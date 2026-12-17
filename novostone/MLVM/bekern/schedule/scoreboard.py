from __future__ import annotations
from .._extra import build

KERNEL = build("bekern.schedule.scoreboard", "schedule", "analysis", "BEKERN schedule kernel: scoreboard.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

