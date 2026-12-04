#!/usr/bin/env python3
"""Render a GitHub-flavoured Markdown summary from MANIFEST.yaml.

MANIFEST.yaml is the source of truth; this script only reads it. The output is
suited to a CI job summary or a checked-in component index.

    python3 scripts/manifest_to_markdown.py
    python3 scripts/manifest_to_markdown.py --scope root -o SUBSYSTEMS.md
    python3 scripts/manifest_to_markdown.py --manifest MANIFEST.yaml --no-legend
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

from manifest import DEFAULT_MANIFEST, ManifestError, load_valid, subsystems, tag_registry


def _cell(value) -> str:
    if isinstance(value, (list, tuple)):
        return ", ".join(str(v) for v in value)
    return "" if value is None else str(value)


def render(doc: dict, scope: str, legend: bool) -> str:
    subs = subsystems(doc)
    if scope != "all":
        subs = [r for r in subs
                if isinstance(r, dict)
                and (r.get("tags", {}) or {}).get("scope") == scope]

    out = []
    out.append("# libstone subsystems")
    out.append("")
    out.append(f"> Generated from `MANIFEST.yaml` "
               f"(schema `{doc.get('schema')}`, {len(subs)} entries shown). "
               f"Do not edit by hand.")
    out.append("")

    headers = ["ID", "Scope", "Status", "Principle", "Kind", "Domains", "Summary"]
    rows = []
    for rec in subs:
        tags = rec.get("tags", {}) or {}
        summary = _cell(rec.get("summary"))
        # Keep the table compact: one line, no embedded pipes or newlines.
        summary = summary.replace("|", "\\|").replace("\n", " ").strip()
        rows.append([
            f"`{_cell(rec.get('id'))}`",
            _cell(tags.get("scope")),
            _cell(tags.get("status")),
            _cell(tags.get("principle")),
            _cell(tags.get("kind")),
            _cell(tags.get("domain")),
            summary,
        ])

    out.append("| " + " | ".join(headers) + " |")
    out.append("| " + " | ".join("---" for _ in headers) + " |")
    for row in rows:
        out.append("| " + " | ".join(row) + " |")
    out.append("")

    if legend:
        out.append("## Declared tag vocabulary")
        out.append("")
        out.append("Every tag used above is declared beforehand in "
                   "`tag_registry`. Dimensions:")
        out.append("")
        reg = tag_registry(doc)
        for name, spec in reg.items():
            if not isinstance(spec, dict):
                continue
            values = spec.get("values", {})
            value_names = ", ".join(f"`{v}`" for v in values) if isinstance(values, dict) else ""
            out.append(f"- **{name}** (cardinality `{spec.get('cardinality', '?')}`): "
                       f"{value_names}")
        out.append("")

    return "\n".join(out) + "\n"


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument("--manifest", default=str(DEFAULT_MANIFEST),
                        help="path to MANIFEST.yaml")
    parser.add_argument("--scope", choices=["all", "root", "component"],
                        default="all", help="which entries to include")
    parser.add_argument("--no-legend", action="store_true",
                        help="omit the declared-tag-vocabulary section")
    parser.add_argument("-o", "--output",
                        help="write to a file instead of stdout")
    args = parser.parse_args(argv)

    try:
        doc = load_valid(args.manifest)
        text = render(doc, args.scope, legend=not args.no_legend)
        if args.output:
            Path(args.output).write_text(text, encoding="utf-8")
        else:
            sys.stdout.write(text)
    except (ManifestError, OSError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
