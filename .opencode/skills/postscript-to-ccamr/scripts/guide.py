"""List or read PostScript command references. Run from the libstone root."""
from html.parser import HTMLParser
from pathlib import Path
import argparse
import re
import hashlib
import sys


class MainText(HTMLParser):
    def __init__(self):
        super().__init__()
        self.active = False

    def handle_starttag(self, tag, attrs):
        if tag == "main":
            self.active = True
        elif self.active and tag in {"br", "p", "li", "pre", "h2", "h3", "tr", "td", "th"}:
            print()

    def handle_data(self, data):
        if self.active:
            print(data, end="")

    def handle_endtag(self, tag):
        if tag == "main":
            self.active = False


pages_dir = Path(".aux/sources-of-truth/postscript-guide/commands/references")
pages = {p.parent.name: p for p in sorted(pages_dir.glob("*/index.html"))}
if not pages:
    sys.exit("No command references found. Run from the libstone root.")
cli = argparse.ArgumentParser(description=__doc__)
cli.add_argument("--audit", action="store_true", help="print operator coverage as TSV")
cli.add_argument("slugs", nargs="*")
args = cli.parse_args()
targets = {}
for slug in pages:
    if not re.fullmatch(r"[a-z][a-z0-9_-]*", slug):
        sys.exit(f"Review unsafe reference slug: {slug}")
    entries = {"brackets": [("[", "lbracket"), ("]", "rbracket")],
               "psindex": [("index", "index")]}.get(slug, [(slug, slug)])
    for operator, stem in entries:
        if stem in targets:
            sys.exit(f"Duplicate output: {stem}.lua")
        targets[stem] = (slug, operator)
if args.audit:
    print("status", "slug", "operator", "output", "sha256", sep="\t")
if not args.audit and not args.slugs:
    print(*pages, sep="\n")
    sys.exit(0)
for slug in args.slugs or sorted(pages):
    path = pages.get(slug)
    if path is None:
        sys.exit(f"Unknown slug {slug}. Use psindex for index and brackets for [ and ].")
    raw = path.read_bytes()
    digest = hashlib.sha256(raw).hexdigest()
    if args.audit:
        for stem, (owner, operator) in targets.items():
            if owner != slug:
                continue
            dst = Path("quoinstone/Postscript/Commands") / (stem + ".lua")
            state = "missing"
            if dst.is_file():
                stamp = f"-- Guide: {path} sha256={digest}"
                state = "matched" if stamp in dst.read_text(encoding="utf-8").splitlines() else "review"
            print(state, slug, operator, dst, digest, sep="\t")
        continue
    print(f"-- Guide: {path} sha256={digest}")
    parser = MainText()
    parser.feed(raw.decode("utf-8"))
    parser.close()
    print()
