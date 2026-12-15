"""Read local infobank evidence as JSON Lines. Python 3.9+."""
import argparse
import csv
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
BANK = ROOT / ".aux/sources-of-truth/infobank"


def emit(**record):
    print(json.dumps(record, ensure_ascii=False))


def files(directory):
    for path in sorted(directory.iterdir()):
        if path.is_symlink():
            continue
        if path.is_dir():
            yield from files(path)
        elif path.is_file():
            yield path


def rows(stream, mode):
    if mode == "lines":
        for number, line in enumerate(stream, 1):
            yield number, number, line.rstrip("\r\n"), {}
        return

    reader = csv.reader(stream, skipinitialspace=True, strict=True)
    header = next(reader, []) if mode == "csv" else None
    if header is not None and (len(set(header)) != len(header) or "" in header):
        raise ValueError("missing or duplicate CSV columns")
    while True:
        start = reader.line_num + 1
        values = next(reader, None)
        if values is None:
            break
        if not values:
            continue
        if header is not None and len(header) != len(values):
            raise ValueError(f"CSV width mismatch at line {start}")
        fields = dict(zip(header, values)) if header is not None else values
        yield start, reader.line_num, "\t".join(values), {"fields": fields}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("query", nargs="?", help="case-insensitive literal by default")
    parser.add_argument("--source", action="append", help="repeat for multiple collections")
    parser.add_argument("--glob", default="*", help="path suffix glob, e.g. '*.td'")
    parser.add_argument("--regex", action="store_true", help="Python regex with optional named captures")
    parser.add_argument("--case-sensitive", action="store_true")
    parser.add_argument("--mode", choices=["lines", "csv", "csv-no-header"], default="lines")
    parser.add_argument("--limit", type=int, default=30, help="maximum results, 0 for all")
    listing = parser.add_mutually_exclusive_group()
    listing.add_argument("--list", action="store_true", help="list collections and file counts")
    listing.add_argument("--files", action="store_true", help="list matching paths")
    args = parser.parse_args()
    if not BANK.is_dir() or BANK.resolve() != BANK:
        parser.error(f"missing or symlinked infobank: {BANK}")
    sources = {p.name: p for p in sorted(BANK.iterdir()) if not p.is_symlink() and p.is_dir()}
    unknown = set(args.source or []) - sources.keys()
    if unknown:
        parser.error(f"unknown source(s): {sorted(unknown)}. Try --list")
    if args.limit < 0 or not args.glob:
        parser.error("use a nonnegative limit and a nonempty glob")
    if (args.list or args.files) and args.query is not None:
        parser.error("listing does not take a query")
    if not (args.list or args.files or args.query):
        parser.error("provide a query, --list or --files")
    query = args.query or ""
    try:
        pattern = re.compile(query if args.regex else re.escape(query),
                             0 if args.case_sensitive else re.I)
    except re.error as error:
        parser.error(str(error))

    count = 0
    for name in sorted(set(args.source or sources)):
        paths = (p for p in files(sources[name]) if p.relative_to(BANK).match(args.glob))
        if args.list:
            emit(source=name, files=sum(1 for _ in paths))
            continue
        for path in paths:
            location = path.relative_to(ROOT).as_posix()
            if args.files:
                if args.limit and count >= args.limit:
                    print("File list truncated. Use --limit 0.", file=sys.stderr)
                    return 0
                emit(path=location)
                count += 1
                continue
            if args.mode != "lines" and path.suffix.lower() != ".csv":
                continue
            with path.open("rb") as probe:
                if b"\0" in probe.read(8192):
                    continue
            with path.open(encoding="utf-8-sig", errors="replace", newline="") as stream:
                try:
                    for start, end, text, data in rows(stream, args.mode):
                        match = pattern.search(text)
                        if not match:
                            continue
                        if match.groupdict():
                            data["captures"] = match.groupdict()
                        if args.mode == "lines":
                            data["text"] = text
                        emit(path=location, line=start, end_line=end, **data)
                        count += 1
                        if args.limit and count >= args.limit:
                            print("Result limit reached. Use --limit 0 for all.", file=sys.stderr)
                            return 0
                except (csv.Error, ValueError) as error:
                    parser.error(f"{location}: {error}")
    return 0 if args.list or count else 1


if __name__ == "__main__":
    try:
        sys.exit(main())
    except OSError as error:
        sys.exit(f"Read failed: {error}")
