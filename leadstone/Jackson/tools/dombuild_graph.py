#!/usr/bin/env python3
"""DOMBuild build-graph exporters.

Renders a native build DAG as JSON, YAML or Graphviz DOT. JSON needs no
dependencies; YAML is emitted natively (no PyYAML requirement) so exports work
in a sandbox with a minimal interpreter.
"""
from __future__ import annotations

import json
import sys
from typing import Any

FORMATS = ("json", "yaml", "dot")


# ── JSON ─────────────────────────────────────────────────────────────

def to_json(graph: dict[str, Any], *, indent: int = 2) -> str:
    return json.dumps(graph, indent=indent, sort_keys=True) + "\n"


# ── YAML (emitted directly; keeps exports dependency-free) ───────────

_YAML_PLAIN_UNSAFE = set('{}[]&*#?|-<>=!%@`"\'')

# YAML 1.1 resolves these bare words to booleans, so they must be quoted or a
# legitimate string key such as "no" silently becomes False.
_YAML_BOOL_LIKE = frozenset({
    "y", "Y", "yes", "Yes", "YES", "n", "N", "no", "No", "NO",
    "on", "On", "ON", "off", "Off", "OFF", "true", "True", "TRUE",
    "false", "False", "FALSE", "null", "Null", "NULL", "~",
})


def _yaml_scalar(value: Any) -> str:
    if value is None:
        return "null"
    if value is True:
        return "true"
    if value is False:
        return "false"
    if isinstance(value, (int, float)):
        return repr(value)
    text = str(value)
    if text == "":
        return '""'
    if text in _YAML_BOOL_LIKE:
        return '"' + text + '"'
    if text.strip() != text:
        return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'
    if text[0] in _YAML_PLAIN_UNSAFE or ":" in text or "#" in text:
        return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'
    try:
        float(text)
        return f'"{text}"'
    except ValueError:
        return text


def _yaml_key(value: Any) -> str:
    return _yaml_scalar(value)


def _yaml_node(value: Any, indent: int) -> list[str]:
    """Emit a value nested under a mapping key or sequence dash.

    Returns the lines belonging to this value, already indented.
    """
    pad = " " * indent
    if isinstance(value, dict):
        if not value:
            return ["{}"]
        lines: list[str] = []
        for key, item in value.items():
            key_text = _yaml_key(key)
            if isinstance(item, dict) and item:
                lines.append(f"{pad}{key_text}:")
                lines.extend(_yaml_node(item, indent + 2))
            elif isinstance(item, list) and item:
                lines.append(f"{pad}{key_text}:")
                lines.extend(_yaml_node(item, indent + 2))
            elif isinstance(item, dict):
                lines.append(f"{pad}{key_text}: {{}}")
            elif isinstance(item, list):
                lines.append(f"{pad}{key_text}: []")
            else:
                lines.append(f"{pad}{key_text}: {_yaml_scalar(item)}")
        return lines
    if isinstance(value, list):
        if not value:
            return ["[]"]
        lines = []
        for item in value:
            if isinstance(item, (dict, list)) and item:
                nested = _yaml_node(item, indent + 2)
                # Hoist the first nested line onto the dash.
                lines.append(f"{pad}- {nested[0].lstrip()}")
                lines.extend(nested[1:])
            else:
                if isinstance(item, dict):
                    lines.append(f"{pad}- {{}}")
                elif isinstance(item, list):
                    lines.append(f"{pad}- []")
                else:
                    lines.append(f"{pad}- {_yaml_scalar(item)}")
        return lines
    return [f"{pad}{_yaml_scalar(value)}"]


def to_yaml(graph: dict[str, Any]) -> str:
    return "\n".join(_yaml_node(graph, 0)) + "\n"


# ── Graphviz DOT ─────────────────────────────────────────────────────

_NODE_COLORS = {
    "scan": "#dbeafe",
    "compile": "#dcfce7",
    "archive": "#fef9c3",
    "link": "#fed7aa",
    "install": "#e9d5ff",
    "run": "#fecaca",
    "bytecode": "#e0e7ff",
}

_SHAPES = {
    "scan": "box",
    "compile": "box",
    "archive": "cylinder",
    "link": "hexagon",
}


def _dot_id(node_id: str) -> str:
    return '"' + node_id.replace('"', '\\"') + '"'


def _dot_escape(text: str) -> str:
    return text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n")


def _dot_nodes_block(graph: dict[str, Any], indent: str) -> list[str]:
    """Render a flat node/edge graph (the native DAG of a single package)."""
    lines: list[str] = []
    for node in graph.get("nodes", []):
        kind = node.get("kind", "")
        fill = _NODE_COLORS.get(kind, "#f1f5f9")
        shape = _SHAPES.get(kind, "box")
        label = _dot_escape(node.get("label", node.get("id", "")))
        lines.append(
            f'{indent}{_dot_id(node.get("id", ""))} '
            f'[label="{label}\\n({kind})", fillcolor="{fill}", shape={shape}];'
        )
    for edge in graph.get("edges", []):
        source, target = edge.get("source", ""), edge.get("target", "")
        if source not in {n.get("id") for n in graph.get("nodes", [])}:
            continue
        style = "dashed" if edge.get("kind") == "produces" else "solid"
        lines.append(f"{indent}{_dot_id(source)} -> {_dot_id(target)} [style={style}];")
    return lines


def to_dot(graph: dict[str, Any], *, name: str = "dombuild") -> str:
    """Render a build graph.

    Two shapes are accepted: a composed {packages, edges} graph produced by the
    driver's graph command, or a flat {nodes, edges} native DAG.
    """
    lines = [
        f"digraph {_dot_id(name)} {{",
        "    rankdir=LR;",
        "    compound=true;",
        '    graph [fontname="Helvetica", labelloc="t", '
        f'label={_dot_id(name)}];',
        '    node  [fontname="Helvetica", shape=box, style=filled, '
        'fillcolor="#ffffff", fontsize=10];',
        '    edge  [fontname="Helvetica", color="#64748b"];',
        "",
    ]
    packages = graph.get("packages")
    if packages is None:
        lines += _dot_nodes_block(graph, "    ")
        lines.append("}")
        return "\n".join(lines) + "\n"

    # Composed graph: one cluster per package, plus package-level edges.
    package_ids: set[str] = set()
    for package in packages:
        name_of = package.get("package", "")
        package_ids.add(name_of)
        kind = package.get("kind", "")
        header = f'{name_of} ({kind})'
        lines.append(f"    subgraph {_dot_id('cluster_' + name_of)} {{")
        lines.append(f'        label={_dot_id(header)};')
        lines.append('        style="rounded"; color="#cbd5e1";')
        internal = {"nodes": package.get("nodes", []), "edges": package.get("edges", [])}
        lines += _dot_nodes_block(internal, "        ")
        lines.append("    }")
        lines.append("")

    lines.append("    // package dependencies")
    for edge in graph.get("edges", []):
        source, target = edge.get("source", ""), edge.get("target", "")
        if source in package_ids and target in package_ids:
            lines.append(
                f'    {_dot_id(source)} -> {_dot_id(target)} '
                '[style=bold, color="#334155", ltail=cluster_' + source + ", lhead=cluster_" + target + '];'
            )
    lines.append("}")
    return "\n".join(lines) + "\n"


# ── Dispatch ─────────────────────────────────────────────────────────

def render(graph: dict[str, Any], fmt: str, *, name: str = "dombuild") -> str:
    if fmt == "json":
        return to_json(graph)
    if fmt == "yaml":
        return to_yaml(graph)
    if fmt == "dot":
        return to_dot(graph, name=name)
    raise ValueError(f"unsupported graph format {fmt!r}; use json, yaml or dot")


def main(argv: list[str] | None = None) -> int:
    import argparse

    parser = argparse.ArgumentParser(description="Render a DOMBuild build graph")
    parser.add_argument("--format", choices=FORMATS, default="json")
    parser.add_argument("--name", default="dombuild")
    parser.add_argument("input", nargs="?", default="-")
    options = parser.parse_args(argv)

    text = sys.stdin.read() if options.input == "-" else open(options.input).read()
    print(render(json.loads(text), options.format, name=options.name), end="")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
