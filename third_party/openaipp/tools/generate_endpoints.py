#!/usr/bin/env python3
"""Generate deterministic low-level endpoint metadata from the vendored spec.

Usage: python3 tools/generate_endpoints.py [--check]
"""
from __future__ import annotations

import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
SPEC = ROOT / "third_party" / "openai-openapi" / "openapi.json"
OUT = ROOT / "include" / "OpenAIpp" / "Low" / "Generated.hpp"
METHODS = ("get", "post", "put", "patch", "delete", "head", "options")


def cpp_string(value: str) -> str:
    out = ['"']
    for ch in value:
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\r":
            out.append("\\r")
        elif ch == "\t":
            out.append("\\t")
        elif ord(ch) < 0x20 or ord(ch) > 0x7E:
            out.append("\\u%04x" % ord(ch))
        else:
            out.append(ch)
    out.append('"')
    return "".join(out)


def sanitize(operation_id: str) -> str:
    name = re.sub(r"(?<=[a-z0-9])(?=[A-Z])", "_", operation_id)
    name = re.sub(r"(?<=[A-Z])(?=[A-Z][a-z])", "_", name)
    name = re.sub(r"[^A-Za-z0-9]+", "_", name).strip("_").lower()
    if not name:
        name = "endpoint"
    if name[0].isdigit():
        name = "_" + name
    return name


def schema_name(schema) -> str:
    if not isinstance(schema, dict):
        return ""
    ref = schema.get("$ref")
    if isinstance(ref, str):
        return ref.rsplit("/", 1)[-1]
    if schema.get("type"):
        return str(schema.get("type"))
    return ""


def collect() -> tuple[dict, list[dict]]:
    spec = json.loads(SPEC.read_text(encoding="utf-8"))
    endpoints = []
    used: dict[str, int] = {}
    for path, item in spec.get("paths", {}).items():
        if not isinstance(item, dict):
            continue
        shared = item.get("parameters", [])
        for method in METHODS:
            operation = item.get(method)
            if not isinstance(operation, dict):
                continue
            operation_id = operation.get("operationId") or (method + "_" + path)
            identifier = sanitize(operation_id)
            count = used.get(identifier, 0) + 1
            used[identifier] = count
            if count > 1:
                identifier = "%s_%d" % (identifier, count)

            params = []
            for param in list(shared) + list(operation.get("parameters", [])):
                if not isinstance(param, dict):
                    continue
                name = param.get("name")
                location = param.get("in")
                if isinstance(name, str) and isinstance(location, str):
                    params.append("%s:%s" % (name, location))

            request_schema = ""
            body = operation.get("requestBody")
            if isinstance(body, dict):
                content = body.get("content", {})
                if isinstance(content, dict):
                    for media in sorted(content):
                        schema = schema_name(content[media].get("schema"))
                        if schema:
                            request_schema = schema
                            break

            response_schema = ""
            responses = operation.get("responses", {})
            if isinstance(responses, dict):
                for status in sorted(responses):
                    if not str(status).startswith("2"):
                        continue
                    response = responses[status]
                    if not isinstance(response, dict):
                        continue
                    content = response.get("content", {})
                    if not isinstance(content, dict):
                        continue
                    for media in sorted(content):
                        schema = schema_name(content[media].get("schema"))
                        if schema:
                            response_schema = schema
                            break
                    if response_schema:
                        break

            raw_path = path
            query = ""
            if "?" in raw_path:
                raw_path, query = raw_path.split("?", 1)

            endpoints.append(
                {
                    "operation_id": operation_id,
                    "identifier": identifier,
                    "method": method.upper(),
                    "path": raw_path,
                    "query": query,
                    "deprecated": bool(operation.get("deprecated", False)),
                    "parameters": ",".join(params),
                    "request_schema": request_schema,
                    "response_schema": response_schema,
                }
            )
    endpoints.sort(key=lambda e: (e["operation_id"], e["method"], e["path"]))
    return spec, endpoints


def render() -> str:
    spec, endpoints = collect()
    info = spec.get("info", {})
    lines = [
        "/// @file OpenAIpp/Low/Generated.hpp",
        "/// @brief Generated endpoint metadata. Do not hand-edit.",
        "/// Regenerate with: python3 tools/generate_endpoints.py",
        "#pragma once",
        "",
        "#include <array>",
        "#include <cstddef>",
        "#include <string_view>",
        "",
        "namespace openapipp::low::generated",
        "{",
        'inline constexpr std::string_view openapi_version = %s;'
        % cpp_string(str(spec.get("openapi", ""))),
        'inline constexpr std::string_view api_version = %s;'
        % cpp_string(str(info.get("version", ""))),
        "",
        "struct Endpoint",
        "{",
        "  std::string_view operation_id;",
        "  std::string_view method;",
        "  std::string_view path;",
        "  std::string_view query;",
        "  std::string_view identifier;",
        "  bool deprecated = false;",
        "  std::string_view parameters;",
        "  std::string_view request_schema;",
        "  std::string_view response_schema;",
        "};",
        "",
        "inline constexpr std::array<Endpoint, %d> endpoints{{" % len(endpoints),
    ]
    for e in endpoints:
        lines.extend(
            [
                "  Endpoint{ %s, %s, %s, %s, %s, %s, %s, %s, %s },"
                % (
                    cpp_string(e["operation_id"]),
                    cpp_string(e["method"]),
                    cpp_string(e["path"]),
                    cpp_string(e["query"]),
                    cpp_string(e["identifier"]),
                    "true" if e["deprecated"] else "false",
                    cpp_string(e["parameters"]),
                    cpp_string(e["request_schema"]),
                    cpp_string(e["response_schema"]),
                )
            ]
        )
    lines.extend(["}};", ""])
    seen = set()
    for e in endpoints:
        identifier = e["identifier"] + "_path"
        if identifier in seen:
            continue
        seen.add(identifier)
        lines.append(
            "inline constexpr std::string_view %s = %s;"
            % (identifier, cpp_string(e["path"]))
        )
    lines.extend(
        [
            "",
            "inline const Endpoint *",
            "find (std::string_view operation_id) noexcept",
            "{",
            "  for (const auto &endpoint : endpoints)",
            "    if (endpoint.operation_id == operation_id)",
            "      return &endpoint;",
            "  return nullptr;",
            "}",
            "} // namespace openapipp::low::generated",
            "",
        ]
    )
    return "\n".join(lines)


def main() -> int:
    content = render()
    if "--check" in sys.argv:
        current = OUT.read_text(encoding="utf-8") if OUT.exists() else ""
        if current != content:
            print("generated header is out of date: %s" % OUT, file=sys.stderr)
            return 1
        print("generated header is up to date")
        return 0
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(content, encoding="utf-8", newline="\n")
    print("wrote %s" % OUT)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
