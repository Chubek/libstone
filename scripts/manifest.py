#!/usr/bin/env python3
"""Tooling for the canonical libstone MANIFEST.yaml.

MANIFEST.yaml is the single source of truth. This tool never regenerates it; it
only reads, validates and queries it. Every tag a subsystem carries must be
declared beforehand in ``tag_registry``; ``validate`` enforces that contract.

Commands
--------
    validate   check schema, tag vocabulary, references and declared paths
    list       filter subsystems and print them (ids | table | json | yaml)
    show       print one subsystem in full
    tags       print the declared tag vocabulary
    stats      count subsystems grouped by each tag dimension
    graph      emit the subsystem dependency graph (dot | json)

Typical use
-----------
    python3 scripts/manifest.py validate
    python3 scripts/manifest.py validate --strict-paths --json
    python3 scripts/manifest.py list --tag status=functional --tag scope=root
    python3 scripts/manifest.py list --domain binary-tooling --format table
    python3 scripts/manifest.py stats --json
    python3 scripts/manifest.py graph --format dot -o subsystems.dot
    python3 scripts/manifest.py show cornerstone/Archon --json

Exit codes are CI-friendly: ``validate`` exits 0 when valid and 1 on any error.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from collections import Counter
from pathlib import Path

try:
    import yaml
except ImportError:  # JSON manifests can be read without PyYAML.
    yaml = None

SCHEMA = "libstone.manifest/v1"
REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_MANIFEST = REPO_ROOT / "MANIFEST.yaml"

# Dimensions whose value must be present on every subsystem. If the manifest
# declares conventions.required_tag_dimensions, that list wins.
DEFAULT_REQUIRED_DIMENSIONS = ["principle", "status", "scope", "kind", "domain"]
DEFAULT_PATH_FIELDS = ["path", "entrypoint", "docs", "completion.evidence"]
TAG_NAME = re.compile(r"[a-z][a-z0-9]*(?:-[a-z0-9]+)*")


class ManifestError(Exception):
    """Raised when the manifest cannot be read or queried."""


if yaml is not None:
    class ManifestLoader(yaml.SafeLoader):
        """Load mappings without silently overwriting duplicate keys."""

        def construct_mapping(self, node, deep=False):
            mapping = super().construct_mapping(node, deep=deep)
            if len(mapping) != len(node.value):
                raise yaml.constructor.ConstructorError(
                    None, None, "duplicate mapping key", node.start_mark
                )
            return mapping


# ---------------------------------------------------------------------------
# Loading and small helpers
# ---------------------------------------------------------------------------

def load(path=None) -> dict:
    """Load and parse MANIFEST.yaml, raising ManifestError on failure."""
    p = Path(path) if path is not None else DEFAULT_MANIFEST
    try:
        text = p.read_text(encoding="utf-8")
    except (OSError, UnicodeError) as exc:
        raise ManifestError(f"cannot read {p}: {exc}") from exc
    if p.suffix.lower() == ".json":
        def unique_object(pairs):
            obj = {}
            for key, value in pairs:
                if key in obj:
                    raise ValueError(f"duplicate mapping key: {key}")
                obj[key] = value
            return obj
        try:
            doc = json.loads(text, object_pairs_hook=unique_object)
        except ValueError as exc:
            raise ManifestError(f"{p} is not valid JSON: {exc}") from exc
    else:
        if yaml is None:
            raise ManifestError("PyYAML is required to read YAML manifests")
        try:
            doc = yaml.load(text, Loader=ManifestLoader)
        except yaml.YAMLError as exc:
            raise ManifestError(f"{p} is not valid YAML: {exc}") from exc
    if not isinstance(doc, dict):
        raise ManifestError(f"{p}: top level must be a mapping")
    return doc


def tag_registry(doc: dict) -> dict:
    reg = doc.get("tag_registry")
    return reg if isinstance(reg, dict) else {}


def subsystems(doc: dict) -> list:
    subs = doc.get("subsystems")
    return subs if isinstance(subs, list) else []


def _singleton_dims(reg: dict) -> set:
    return {name for name, spec in reg.items()
            if isinstance(spec, dict) and spec.get("cardinality") == "one"}


def _declared_values(reg: dict, dimension: str) -> set:
    spec = reg.get(dimension)
    if not isinstance(spec, dict):
        return set()
    values = spec.get("values")
    if not isinstance(values, dict):
        return set()
    return set(values.keys())


def _get_field(record: dict, dotted: str):
    """Resolve a dotted path such as ``tags.status`` into a record."""
    cur = record
    for part in dotted.split("."):
        if isinstance(cur, dict) and part in cur:
            cur = cur[part]
        else:
            return None
    return cur


def _relative_path(value) -> bool:
    return (isinstance(value, str) and bool(value.strip())
            and not Path(value).is_absolute() and ".." not in Path(value).parts
            and Path(value) != Path(".") and "\0" not in value)


def _string_list(value) -> bool:
    return isinstance(value, list) and all(isinstance(item, str) for item in value)


def _filter_value(record: dict, dimension: str, wanted: str) -> bool:
    """Return True if the record carries ``dimension=wanted``."""
    tags = record.get("tags", {})
    if dimension not in tags:
        return False
    value = tags[dimension]
    if isinstance(value, list):
        return wanted in value
    return value == wanted


# ---------------------------------------------------------------------------
# Validation
# ---------------------------------------------------------------------------

def validate(doc: dict, root: Path, strict_paths: bool = False):
    """Return (errors, warnings). ``errors`` are contract violations."""
    errors: list[str] = []
    warnings: list[str] = []

    schema = doc.get("schema")
    if schema != SCHEMA:
        errors.append(f"schema is {schema!r}, expected {SCHEMA!r}")

    reg = tag_registry(doc)
    if not reg:
        errors.append("tag_registry is missing or empty")
    else:
        for name, spec in reg.items():
            if not isinstance(name, str) or not TAG_NAME.fullmatch(name):
                errors.append(f"invalid tag dimension name {name!r}")
            if not isinstance(spec, dict):
                errors.append(f"tag_registry.{name} must be a mapping")
                continue
            if spec.get("cardinality") not in ("one", "many"):
                errors.append(
                    f"tag_registry.{name}.cardinality must be 'one' or 'many'"
                )
            values = spec.get("values")
            if not isinstance(values, dict) or not values:
                errors.append(f"tag_registry.{name}.values must be a nonempty mapping")
                continue
            for value, description in values.items():
                if not isinstance(value, str) or not TAG_NAME.fullmatch(value):
                    errors.append(f"tag_registry.{name}: invalid tag value {value!r}")
                if not isinstance(description, str) or not description.strip():
                    errors.append(f"tag_registry.{name}.{value}: missing description")

    conv = doc.get("conventions", {})
    if not isinstance(conv, dict):
        errors.append("conventions must be a mapping")
        conv = {}
    settings = {}
    for key, default in (
        ("required_tag_dimensions", DEFAULT_REQUIRED_DIMENSIONS),
        ("path_fields", DEFAULT_PATH_FIELDS),
        ("support_paths", []),
    ):
        value = conv.get(key, default)
        if not _string_list(value):
            errors.append(f"conventions.{key} must be a list of strings")
            value = default
        settings[key] = value
    required = set(DEFAULT_REQUIRED_DIMENSIONS) | set(settings["required_tag_dimensions"])
    path_fields = dict.fromkeys(DEFAULT_PATH_FIELDS + settings["path_fields"])
    support = [Path(path) for path in settings["support_paths"] if _relative_path(path)]

    subs = subsystems(doc)
    if not subs:
        errors.append("subsystems is missing or empty")
        return errors, warnings

    known_ids: dict[str, dict] = {}
    known_paths: set[str] = set()
    for rec in subs:
        if isinstance(rec, dict) and isinstance(rec.get("id"), str):
            if rec["id"] in known_ids:
                errors.append(f"duplicate subsystem id {rec['id']!r}")
            known_ids[rec["id"]] = rec
        if isinstance(rec, dict) and isinstance(rec.get("path"), str):
            known_paths.add(rec["path"].rstrip("/"))

    singletons = _singleton_dims(reg)

    for index, rec in enumerate(subs):
        label = rec.get("id", f"#{index}") if isinstance(rec, dict) else f"#{index}"
        if not isinstance(rec, dict):
            errors.append(f"{label}: subsystem entry must be a mapping")
            continue
        if not isinstance(rec.get("id"), str) or not rec["id"]:
            errors.append(f"{label}: missing string id")
        if not isinstance(rec.get("summary"), str) or not rec["summary"].strip():
            errors.append(f"{label}: missing string summary")
        if not _relative_path(rec.get("path")):
            errors.append(f"{label}: path must be a repository-relative path")

        tags = rec.get("tags")
        if not isinstance(tags, dict):
            errors.append(f"{label}: tags must be a mapping")
            continue

        for dimension in sorted(required):
            if dimension not in tags:
                errors.append(f"{label}: missing required tag dimension '{dimension}'")

        for dimension, value in tags.items():
            if dimension not in reg:
                errors.append(f"{label}: tag dimension '{dimension}' is not declared")
                continue
            declared = _declared_values(reg, dimension)
            if dimension in singletons:
                if not isinstance(value, str):
                    errors.append(
                        f"{label}: tag '{dimension}' must be a single value "
                        f"(cardinality one), got {type(value).__name__}"
                    )
                elif value not in declared:
                    errors.append(
                        f"{label}: tag {dimension}={value!r} is not a declared value"
                    )
            else:
                items = value if isinstance(value, list) else [value]
                if not isinstance(value, list):
                    errors.append(
                        f"{label}: tag '{dimension}' must be a list of values "
                        f"(cardinality many)"
                    )
                elif not items or (_string_list(items) and len(set(items)) != len(items)):
                    errors.append(f"{label}: tag '{dimension}' must have distinct, nonempty values")
                for item in items:
                    if not isinstance(item, str) or item not in declared:
                        errors.append(
                            f"{label}: tag {dimension}={item!r} is not a declared value"
                        )

        # A component must point at a real root subsystem.
        if tags.get("scope") == "component":
            parent = rec.get("parent")
            if not isinstance(parent, str) or parent not in known_ids:
                errors.append(f"{label}: parent must be a subsystem id")
            else:
                parent_tags = known_ids[parent].get("tags")
                if not isinstance(parent_tags, dict) or parent_tags.get("scope") != "root":
                    errors.append(f"{label}: parent {parent!r} must have scope=root")
        elif "parent" in rec:
            errors.append(f"{label}: only components may declare a parent")

        # Reference integrity for dependency-style fields.
        for relation in ("depends_on", "consumed_by"):
            refs = rec.get(relation, [])
            if not isinstance(refs, list):
                errors.append(f"{label}: {relation} must be a list")
                continue
            for name in refs:
                if not isinstance(name, str):
                    errors.append(f"{label}: {relation} has a non-string entry")
                    continue
                if name in known_ids or name.rstrip("/") in known_paths:
                    continue
                if _relative_path(name):
                    path = Path(name)
                    if (root / path).exists() or any(
                        path == prefix or prefix in path.parents for prefix in support
                    ):
                        continue
                errors.append(f"{label}: {relation} names unknown id/path {name!r}")

        # Declared filesystem paths: warn by default (may be absent in a
        # partial checkout), promote to errors with --strict-paths.
        for field in path_fields:
            value = _get_field(rec, field)
            if value is None:
                continue
            candidates = value if isinstance(value, list) else [value]
            for candidate in candidates:
                if not _relative_path(candidate):
                    errors.append(f"{label}: {field} contains an invalid relative path: {candidate!r}")
                    continue
                if not (root / candidate).exists():
                    message = f"{label}: declared path does not exist: {candidate}"
                    (errors if strict_paths else warnings).append(message)

    return errors, warnings


def load_valid(path) -> dict:
    doc = load(path)
    errors, _ = validate(doc, REPO_ROOT)
    if errors:
        raise ManifestError("\n".join(errors))
    return doc


# ---------------------------------------------------------------------------
# Command implementations
# ---------------------------------------------------------------------------

def cmd_validate(args) -> int:
    try:
        doc = load(args.manifest)
    except ManifestError as exc:
        doc, errors, warnings = {}, [str(exc)], []
    else:
        errors, warnings = validate(doc, REPO_ROOT, strict_paths=args.strict_paths)
    if args.json:
        print(json.dumps({
            "schema": doc.get("schema"),
            "subsystems": len(subsystems(doc)),
            "errors": errors,
            "warnings": warnings,
            "valid": not errors,
        }, indent=2))
    else:
        for w in warnings:
            print("WARN:  " + w)
        for e in errors:
            print("ERROR: " + e, file=sys.stderr)
        if errors:
            print(f"INVALID: {len(errors)} error(s), {len(warnings)} warning(s)",
                  file=sys.stderr)
        else:
            print(f"VALID: schema={doc.get('schema')} "
                  f"subsystems={len(subsystems(doc))} "
                  f"dimensions={len(tag_registry(doc))} "
                  f"warnings={len(warnings)}")
    return 1 if errors else 0


def _apply_filters(doc: dict, args) -> list:
    filters = []
    for spec in args.tag:
        dimension, separator, value = spec.partition("=")
        if not separator or not dimension or not value:
            raise ManifestError(f"--tag expects DIM=VALUE, got {spec!r}")
        filters.append((dimension, value))
    for dimension in DEFAULT_REQUIRED_DIMENSIONS:
        value = getattr(args, dimension)
        if value is not None:
            filters.append((dimension, value))
    registry = tag_registry(doc)
    for dimension, value in filters:
        if value not in _declared_values(registry, dimension):
            raise ManifestError(f"unknown tag {dimension}={value!r}")
    result = [record for record in subsystems(doc)
              if all(_filter_value(record, dimension, value) for dimension, value in filters)]
    if args.id:
        result = [r for r in result if args.id in str(r.get("id", ""))]
    return result


def _flatten(value) -> str:
    if isinstance(value, (list, tuple)):
        return ", ".join(str(v) for v in value)
    if value is None:
        return ""
    return str(value)


def cmd_list(args) -> int:
    doc = load_valid(args.manifest)
    records = _apply_filters(doc, args)

    if args.format == "ids":
        for rec in records:
            print(rec.get("id"))
        return 0

    fields = args.fields.split(",") if args.fields else None
    if fields is None:
        fields = ["id", "tags.scope", "tags.status", "tags.principle",
                  "tags.kind", "tags.domain"]

    projected = []
    for rec in records:
        if args.format in ("json", "yaml") and not args.fields:
            projected.append(rec)
        else:
            projected.append({f: _get_field(rec, f) for f in fields})

    if args.format == "json":
        print(json.dumps(projected, indent=2))
    elif args.format == "yaml":
        if yaml is None:
            raise ManifestError("PyYAML is required to emit YAML")
        print(yaml.safe_dump(projected, sort_keys=False,
                             default_flow_style=False, allow_unicode=True))
    elif args.format == "table":
        headers = [f.split(".")[-1] for f in fields]
        rows = [[_flatten(row.get(f)) for f in fields] for row in projected]
        widths = [max(len(headers[i]), *(len(r[i]) for r in rows)) if rows
                  else len(headers[i]) for i in range(len(headers))]
        print("  ".join(h.ljust(widths[i]) for i, h in enumerate(headers)))
        print("  ".join("-" * w for w in widths))
        for row in rows:
            print("  ".join(row[i].ljust(widths[i]) for i in range(len(row))))
    return 0


def cmd_show(args) -> int:
    doc = load_valid(args.manifest)
    for rec in subsystems(doc):
        if rec.get("id") == args.id:
            if args.json:
                print(json.dumps(rec, indent=2))
            else:
                if yaml is None:
                    raise ManifestError("PyYAML is required to emit YAML")
                print(yaml.safe_dump(rec, sort_keys=False,
                                     default_flow_style=False, allow_unicode=True))
            return 0
    print(f"error: no subsystem with id {args.id!r}", file=sys.stderr)
    return 1


def cmd_tags(args) -> int:
    doc = load_valid(args.manifest)
    reg = tag_registry(doc)
    if args.dimension:
        reg = {k: v for k, v in reg.items() if k == args.dimension}
        if not reg:
            print(f"error: no such dimension {args.dimension!r}", file=sys.stderr)
            return 1
    if args.json:
        print(json.dumps(reg, indent=2))
        return 0
    for name, spec in reg.items():
        spec = spec if isinstance(spec, dict) else {}
        values = spec.get("values", {})
        print(f"{name} (cardinality: {spec.get('cardinality', '?')})")
        if isinstance(spec.get("description"), str):
            print(f"    {spec['description']}")
        for value, desc in (values.items() if isinstance(values, dict) else []):
            print(f"    - {value}: {desc}")
    return 0


def cmd_stats(args) -> int:
    doc = load_valid(args.manifest)
    subs = subsystems(doc)
    reg = tag_registry(doc)
    counts = {}
    for dim in reg:
        counter = Counter()
        for rec in subs:
            tags = rec.get("tags", {})
            value = tags.get(dim)
            if isinstance(value, list):
                for item in value:
                    counter[item] += 1
            elif isinstance(value, str):
                counter[value] += 1
        counts[dim] = dict(sorted(counter.items()))
    scope_counter = Counter(
        rec.get("tags", {}).get("scope", "?") for rec in subs
    )
    report = {
        "schema": doc.get("schema"),
        "total_subsystems": len(subs),
        "by_scope": dict(sorted(scope_counter.items())),
        "by_dimension": counts,
    }
    if args.json:
        print(json.dumps(report, indent=2))
        return 0
    print(f"schema: {report['schema']}")
    print(f"subsystems: {report['total_subsystems']} "
          f"({', '.join(f'{k}={v}' for k, v in report['by_scope'].items())})")
    for dim, values in counts.items():
        print(f"\n[{dim}]")
        for value, n in values.items():
            print(f"    {value}: {n}")
    return 0


def cmd_graph(args) -> int:
    doc = load_valid(args.manifest)
    subs = subsystems(doc)
    nodes = {r["id"] for r in subs}
    edges = []
    seen = set()

    def add(src, dst, relation):
        if src == dst:
            return
        nodes.update((src, dst))
        key = (src, dst, relation)
        if key not in seen:
            seen.add(key)
            edges.append({"from": src, "to": dst, "relation": relation})

    for rec in subs:
        if not isinstance(rec, dict):
            continue
        src = rec.get("id")
        for dep in rec.get("depends_on", []) or []:
            add(src, dep, "depends_on")
        for consumer in rec.get("consumed_by", []) or []:
            # A consumer depends on this subsystem: edge consumer -> subsystem.
            add(consumer, src, "consumed_by")

    if args.format == "json":
        text = json.dumps(edges, indent=2) + "\n"
    else:
        lines = ["digraph libstone {", "    rankdir=LR;",
                 '    node [shape=box, style=rounded];']
        for node in sorted(nodes):
            lines.append(f"    {json.dumps(node, ensure_ascii=False)};")
        for edge in edges:
            src = json.dumps(edge["from"], ensure_ascii=False)
            dst = json.dumps(edge["to"], ensure_ascii=False)
            lines.append(f'    {src} -> {dst} [label="{edge["relation"]}"];')
        lines.append("}")
        text = "\n".join(lines) + "\n"
    if args.output:
        Path(args.output).write_text(text, encoding="utf-8")
        print(f"wrote {args.output} ({len(edges)} edges)")
    else:
        sys.stdout.write(text)
    return 0


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------

def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    sub = parser.add_subparsers(dest="command")

    def add_manifest(p):
        p.add_argument("--manifest", default=str(DEFAULT_MANIFEST),
                       help="path to MANIFEST.yaml (default: repository root)")

    p = sub.add_parser("validate", help="check schema, tags, references and paths")
    add_manifest(p)
    p.add_argument("--strict-paths", action="store_true",
                   help="treat missing declared paths as errors, not warnings")
    p.add_argument("--json", action="store_true", help="emit a JSON report")
    p.set_defaults(func=cmd_validate)

    p = sub.add_parser("list", help="filter and print subsystems")
    add_manifest(p)
    p.add_argument("--tag", action="append", default=[], metavar="DIM=VALUE",
                   help="filter by a declared tag (repeatable, AND-ed)")
    p.add_argument("--status", help="filter by status tag")
    p.add_argument("--scope", help="filter by scope tag")
    p.add_argument("--kind", help="filter by kind tag")
    p.add_argument("--principle", help="filter by principle tag")
    p.add_argument("--domain", help="filter by domain tag")
    p.add_argument("--id", help="filter ids containing this substring")
    p.add_argument("--format", choices=["ids", "table", "json", "yaml"],
                   default="ids")
    p.add_argument("--fields",
                   help="comma-separated dotted field paths (e.g. id,tags.status)")
    p.set_defaults(func=cmd_list)

    p = sub.add_parser("show", help="print one subsystem in full")
    add_manifest(p)
    p.add_argument("id", help="subsystem id")
    p.add_argument("--json", action="store_true", help="emit JSON")
    p.set_defaults(func=cmd_show)

    p = sub.add_parser("tags", help="print the declared tag vocabulary")
    add_manifest(p)
    p.add_argument("--dimension", help="only show this dimension")
    p.add_argument("--json", action="store_true", help="emit JSON")
    p.set_defaults(func=cmd_tags)

    p = sub.add_parser("stats", help="count subsystems by tag dimension")
    add_manifest(p)
    p.add_argument("--json", action="store_true", help="emit JSON")
    p.set_defaults(func=cmd_stats)

    p = sub.add_parser("graph", help="emit the dependency graph")
    add_manifest(p)
    p.add_argument("--format", choices=["dot", "json"], default="dot")
    p.add_argument("-o", "--output", help="write to a file instead of stdout")
    p.set_defaults(func=cmd_graph)

    return parser


def main(argv=None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    if not getattr(args, "command", None):
        parser.print_help()
        return 0
    try:
        return args.func(args)
    except (ManifestError, OSError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
