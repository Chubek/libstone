"""DomSleigh: Python and C-friendly SLEIGH specification parsers."""
from .pspec import (
    ProcessorProperty, RegisterProperties, MemoryMap, ContextData,
    Pspec, ProcessorSpec, parse_pspec, load_pspec,
)
from .slaspec import (
    SleighSpace, SleighToken, SleighVarnode, SleighContext,
    PCodeOperation, SleighConstructor, SleighSpec, Spec,
    parse_slaspec, load_slaspec,
)
from .cspec import (
    CspecRange, CspecVarnode, StackPointer, ParameterEntry,
    Prototype, DataOrganization, Cspec, CompilerSpec,
    parse_cspec, load_cspec,
)
from .preprocessor import PreprocessorError, preprocess, preprocess_file
from .pipeline import Architecture, ArchitectureDescriptor, ParsePipeline, discover_architectures, load_architecture
from .pcp import ProcessorControlPlaneSpec, MPUControlPlane, PCPS
from .pdp import ProcessorDataPlaneSpec, ProcessorDataPlane, PDPS, MemorySpace, ProcessorState, PcodeVM
from .richspec import FieldDef, TokenDef, Macro, Constructor, RichSpec, build_richspec, load_richspec
from .pcode_ir import IRContext, IRNodes, IRParse, parse_ir, lower_pcode, Opcode, IRType, SpaceKind
from .request import RequestBuilder, RequestResult
from .sleigh import Processors, Formats, Items, ProcessorBundle, list_processors, load_processor, load_pcps, load_pdps
from .serialize_json import dumps as json_dumps, to_data

# Parser class aliases for applications that prefer an object-oriented API.
class PspecParser:
    def parse(self, source):
        return parse_pspec(source)

class SlaspecParser:
    def __init__(self, **kwargs):
        self.kwargs = kwargs
    def parse(self, source):
        return parse_slaspec(source, **self.kwargs)

class CspecParser:
    def parse(self, source):
        return parse_cspec(source)

__version__ = "0.2.0"

def parse(source, kind: str | None = None, **kwargs):
    """Parse either pspec XML or slaspec source.

    ``kind`` may be ``"pspec"``, ``"cspec"``, or ``"slaspec"``/``"sleigh"``.
    Without it, XML-looking input is treated as pspec unless a path suffix
    identifies a more specific format.
    """
    if kind is None:
        text = source.decode() if isinstance(source, bytes) else str(source)
        suffix_source = str(source).lower()
        if suffix_source.endswith(".cspec"):
            kind = "cspec"
        elif text.lstrip().startswith("<") or suffix_source.endswith((".pspec", ".psec")):
            kind = "pspec"
        else:
            kind = "slaspec"
    if kind.lower() in {"pspec", "psec", "xml"}:
        return parse_pspec(source)
    if kind.lower() in {"cspec", "compiler_spec", "compiler-spec"}:
        return parse_cspec(source)
    if kind.lower() in {"slaspec", "sleigh", "sinc"}:
        return parse_slaspec(source, **kwargs)
    raise ValueError(f"unknown SLEIGH format: {kind}")

__all__ = [
    "ProcessorProperty", "RegisterProperties", "MemoryMap", "ContextData",
    "Pspec", "ProcessorSpec", "parse_pspec", "load_pspec",
    "SleighSpace", "SleighToken", "SleighVarnode", "SleighContext",
    "PCodeOperation", "SleighConstructor", "SleighSpec", "Spec",
    "parse_slaspec", "load_slaspec", "preprocess", "parse", "json_dumps",
    "CspecRange", "CspecVarnode", "StackPointer", "ParameterEntry",
    "Prototype", "DataOrganization", "Cspec", "CompilerSpec",
    "parse_cspec", "load_cspec",
    "to_data", "PspecParser", "SlaspecParser", "preprocess_file", "PreprocessorError",
    "CspecParser",
    "Architecture", "ParsePipeline", "load_architecture",
    "ArchitectureDescriptor", "discover_architectures",
    "ProcessorControlPlaneSpec", "MPUControlPlane", "PCPS",
    "ProcessorDataPlaneSpec", "ProcessorDataPlane", "PDPS",
    "MemorySpace", "ProcessorState", "PcodeVM",
    "FieldDef", "TokenDef", "Macro", "Constructor", "RichSpec",
    "build_richspec", "load_richspec",
    "IRContext", "IRNodes", "IRParse", "parse_ir", "lower_pcode", "Opcode", "IRType", "SpaceKind",
    "RequestBuilder", "RequestResult",
    "Processors", "Formats", "Items", "ProcessorBundle",
    "list_processors", "load_processor", "load_pcps", "load_pdps",
]
