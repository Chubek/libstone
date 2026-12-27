#!/usr/bin/env python3
"""Check Lua 5.4 compiler constraints without executing the loaded chunk."""

import sys


if __name__ == "__main__":
    sys.dont_write_bytecode = True
    from parser import main

    main(check=True)
