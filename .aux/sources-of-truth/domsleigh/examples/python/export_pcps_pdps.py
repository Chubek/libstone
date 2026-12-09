from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "src"))

from domsleigh.sleigh import Processors, load_processor


bundle = load_processor(Processors.BPF)
bundle.control_plane().dump_to_file("BPF.pcps")
bundle.data_plane().dump_to_file("BPF.pdps")
print("wrote BPF.pcps and BPF.pdps")
