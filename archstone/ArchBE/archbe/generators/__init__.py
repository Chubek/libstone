"""Built-in generator families, all operating on ArchBE SDK sessions."""
from ..core import Generator
from . import irgen, begen, iselgen, ischedgen, rtlgen


def standard_generators():
    return tuple(Generator(module.NAME, module.DESCRIPTION, module.generate)
                 for module in (irgen, begen, iselgen, ischedgen, rtlgen))
