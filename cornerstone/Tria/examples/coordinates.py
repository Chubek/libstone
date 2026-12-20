"""Parse a pair of signed coordinates using Tria's type mode."""

import sys
from dataclasses import dataclass
from typing import Literal

from tria import Parser


@dataclass
class Coordinates:
    opening: Literal["("]
    x: int
    separator: Literal[","]
    y: int
    closing: Literal[")"]


def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit(f"usage: {sys.argv[0]} '(X,Y)'")
    try:
        point = Parser(Coordinates).parse(sys.argv[1])
    except ValueError as error:
        raise SystemExit(str(error)) from None
    print(f"x={point.x} y={point.y}")


if __name__ == "__main__":
    main()
