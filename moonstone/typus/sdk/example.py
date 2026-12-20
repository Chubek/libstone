"""Run from the Typus directory with PYTHONPATH=sdk."""
from pathlib import Path

from typus_sdk import Typus, TypusError


def main():
    book = Path(__file__).resolve().parents[1] / "examples" / "Peano.typ"
    client = Typus()
    try:
        print(client.check(book))
        print("Add(2,3) =", client.normalize(book, "Add(2,3)"))
    except TypusError as exc:
        raise SystemExit(f"Typus query failed: {exc}") from exc


if __name__ == "__main__":
    main()
