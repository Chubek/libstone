"""Register-transfer descriptions and optional executable C99 semantics.

The RTL records are architectural state transitions, not cycle-level HDL.
The typed ArchSem tree is authoritative; unknown semantics are never invented.
"""
import hashlib
import json
import re
from archml import api as ml

NAME = "RTLGen"
DESCRIPTION = "Generate typed register-transfer descriptions and C99 state-transition models"


def generate(session):
    dbs = session.architectures
    if not dbs:
        raise ml.ArchMLError("RTLGen requires an architecture")
    executable = session.options.get("rtl_c99", True)
    if type(executable) is not bool:
        raise ml.ArchMLError("rtl_c99 must be boolean")
    files, catalogue = {}, []
    for db in dbs:
        name = db["architecture"]
        stem = re.sub(r"[^a-zA-Z0-9_]", "_", name)[:48]
        prefix = "rtl_" + stem + "_" + hashlib.sha256(name.encode()).hexdigest()[:12]
        operations = []
        for inst in db["instructions"]:
            sem = inst.get("semantics")
            operations.append({"id": inst["id"], "name": inst["name"],
                               "encoding": {k: inst[k] for k in ("width", "mask", "value", "fields")},
                               "operands": inst["operands"], "status": "specified" if sem is not None else "unknown",
                               "transfer": sem})
        model = {"schema": "archbe-rtl", "version": 1, "architecture": name,
                 "address_width": db["address_width"], "endian": db["endian"],
                 "registers": db["registers"], "state": db.get("state"),
                 "operations": operations}
        files[f"{prefix}/RTL.json"] = json.dumps(model, sort_keys=True, indent=2) + "\n"
        row = {"architecture": name, "model": f"{prefix}/RTL.json", "specified": sum(o["status"]=="specified" for o in operations),
               "unknown": sum(o["status"]=="unknown" for o in operations), "c99": None}
        if executable and row["specified"]:
            try:
                code = ml.generate_emulator(db, prefix=prefix)
                header = ml.generate_emulator_header(db, prefix=prefix)
            except ml.ArchMLError as exc:
                row["c99_unavailable"] = str(exc)
            else:
                files[f"{prefix}/RTL.c"] = code
                files[f"{prefix}/RTL.h"] = header
                row["c99"] = {"source": f"{prefix}/RTL.c", "header": f"{prefix}/RTL.h", "prefix": prefix}
        catalogue.append(row)
    files["RTLManifest.json"] = json.dumps({"version": 1, "targets": catalogue,
        "scope": "architectural state transitions; no clocked hardware or timing guarantees"}, indent=2, sort_keys=True) + "\n"
    return files
