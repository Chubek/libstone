"""Run domtexrc as ``python -m domtexrc`` (with domimpl/domtex on sys.path)."""

import sys

from .cli import main

if __name__ == "__main__":
    sys.exit(main())
