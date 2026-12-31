"""Dedicated IRSynth command line (also available through archbe)."""
from ..__main__ import main as archbe_main

def main(argv=None):
    return archbe_main(argv, prog="irsynth", allow_irgen=False)

if __name__ == "__main__":
    raise SystemExit(main())
