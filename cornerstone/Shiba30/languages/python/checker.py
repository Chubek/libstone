#!/usr/bin/env python3
"""Run CPython's compile-time checks and discard the resulting code object."""

import sys


if __name__ == "__main__":
    sys.dont_write_bytecode = True
    from parser import main

    main(check=True)
