from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "src"))

from domsleigh.request import RequestBuilder
from domsleigh.sleigh import Processors, Formats, Items


with RequestBuilder(Processors.AARCH64) as reqb:
    reqb.set_output_format(Formats.JSON)
    reqb.add_output_item(Items.MNEMONIC)
    reqb.add_output_item(Items.OPCODE)
    result = reqb.run()
    result.map_to_memory("ram", b"\x1f\x20\x03\xd5")
    result.dump_to_file("AARCH64_ITEMS.json")
    print(result.dumps())
