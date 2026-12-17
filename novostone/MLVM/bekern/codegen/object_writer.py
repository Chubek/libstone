from __future__ import annotations
from .._extra import build

KERNEL = build("bekern.codegen.object_writer", "codegen", "analysis", "BEKERN codegen kernel: object writer.")
ADVERTISEMENT = KERNEL.advertisement

def get_advertisement():
    return dict(ADVERTISEMENT)

