from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "src"))

from domsleigh.sleigh import list_processors


for name in list_processors():
    print(name)
