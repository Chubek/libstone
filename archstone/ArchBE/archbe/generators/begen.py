"""Generate a complete existing backend pipeline for a supported target."""
from archml.api import ArchMLError
from ..irgen import generate_ir

NAME = "BEGen"
DESCRIPTION = "Generate IR, pipeline and supported native backend"


def generate(session):
    dbs = session.architectures
    options = session.options
    if not dbs:
        raise ArchMLError("BEGen requires an architecture")
    if len(dbs) > 1 and not options.get("target"):
        raise ArchMLError("BEGen requires explicit target with multiple architectures")
    options.setdefault("profile", "native")
    files = generate_ir(session.representation, dbs, options=options, run_stages=True)
    if options["profile"] == "native" and "BackendManifest.json" not in files:
        raise ArchMLError("selected IR does not support a native backend pipeline")
    return files
