"""Standalone SAT/modulo scheduling tool and target facts."""
from archml.api import ArchMLError
from ..core import Engine
from ..irgen import isched, oracle, targetfacts

NAME = "ISCHEDGen"
DESCRIPTION = "Generate C99 SAT/modulo scheduler and target facts"


def generate(session):
    if not session.architectures:
        raise ArchMLError("ISCHEDGen requires an architecture")
    files = Engine.stage(isched, session)
    files.update(Engine.stage(targetfacts, session))
    if session.options["oracle"]:
        files.update(Engine.stage(oracle, session))
    return files
