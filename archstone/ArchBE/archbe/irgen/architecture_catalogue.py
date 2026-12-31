"""Publish representation-neutral target dialects beside classic pipelines."""
import json
from .target_ir import target_ir_catalogue

STAGE_ORDER=105

def emit(context):
    return {"TargetIR.json":json.dumps(target_ir_catalogue(context["architectures"]),indent=2,sort_keys=True)+"\n"}
