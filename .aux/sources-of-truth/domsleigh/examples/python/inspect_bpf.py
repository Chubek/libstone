from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "src"))

from domsleigh.sleigh import Processors, load_processor


bundle = load_processor(Processors.BPF)
pcps = bundle.control_plane()
pdps = bundle.data_plane()
print(pcps.processor, pcps.endian)
print("registers:", [reg["name"] for reg in pcps.registers[:8]])
print("first opcodes:", [item["mnemonic"] for item in pdps.opcode_patterns()[:8]])
