"""Standalone instruction selection tool and target pattern catalogue."""
from archml.api import ArchMLError
from ..core import Engine
from ..irgen import isel, oracle, targetfacts

NAME = "ISELGen"
DESCRIPTION = "Generate C99 e-graph selector and target pattern bank"


def generate(session):
    if not session.architectures:
        raise ArchMLError("ISELGen requires an architecture")
    files = Engine.stage(isel, session)
    files.update(Engine.stage(targetfacts, session))
    if session.options["oracle"]:
        files.update(Engine.stage(oracle, session))
    return files
