from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "src"))

from domsleigh.pcode_ast import parse_statements
from domsleigh.pdp import PcodeVM, ProcessorState
from domsleigh.slaspec_parser import SlaspecGroup


body = SlaspecGroup("brace", ("local", "tmp", ":", "4", ";", "tmp", "=", "r0", "+", "5", ";", "r1", "=", "tmp", ";"))
state = ProcessorState(registers={"r0": 37})
PcodeVM(state=state).execute(parse_statements(body))
print(state.registers)
