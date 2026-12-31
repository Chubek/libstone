"""IR representations and their existing optional pipeline."""
from ..irgen import generate_ir
from archml.api import ArchMLError

NAME = "IRGen"
DESCRIPTION = "Generate standalone IR representation, optional pipeline"


def generate(session):
    options = session.options
    stages = options.pop("pipeline", False)
    if type(stages) is not bool:
        raise ArchMLError("IRGen pipeline must be boolean")
    return generate_ir(session.representation, session.architectures,
                       options=options, run_stages=stages)
