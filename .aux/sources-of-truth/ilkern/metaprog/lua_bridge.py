"""ILKERN metaprogramming kernel: evaluate textual ``.lua`` blocks.

The DomIL textual surface embeds Lua metaprogramming blocks (``.lua`` … ``.end``)
that emit instructions and define symbols through the ``ldomil`` library. This
kernel is the bridge between the directive expander and a Lua interpreter: it
runs one block against a deterministic ``ldomil`` prelude and returns the
emitted lines and symbol table (SPECS.md 20.2.1, 21.6.4).

The bridge is deliberately policy-free about where Lua comes from: it prefers a
system interpreter (``lua5.4`` … ``luajit``) and falls back to a restricted
built-in evaluator that understands the common ``ldomil.emit``/``ldomil.define``
forms. Both paths are deterministic for a fixed input.
"""

from __future__ import annotations

import re
import shutil
import subprocess
from typing import Any, Mapping

from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import IlkernInputError, make_kernel

#: Lua interpreters tried in order; the first one on ``PATH`` wins.
LUA_CANDIDATES = ("lua5.4", "lua5.3", "lua5.2", "lua", "luajit", "lua5.1")

#: Default wall-clock budget for one embedded block (milliseconds).
DEFAULT_TIMEOUT_MS = 5000

_PRELUDE = r"""
local __emitted = {}
local __symbols = {}
local __unique = 0

local function __push(text) __emitted[#__emitted + 1] = tostring(text) end
local function __fmt(fmt, v) __push(string.format(fmt, v)) end

ldomil = {}
function ldomil.emit(instruction, ...)
  local parts = { tostring(instruction) }
  for i = 1, select('#', ...) do parts[#parts + 1] = tostring(select(i, ...)) end
  __push(table.concat(parts, " "))
end
function ldomil.emit_u8(v) __fmt(".u8 %d", v) end
function ldomil.emit_i8(v) __fmt(".i8 %d", v) end
function ldomil.emit_u16(v) __fmt(".u16 %d", v) end
function ldomil.emit_i16(v) __fmt(".i16 %d", v) end
function ldomil.emit_u32(v) __fmt(".u32 %d", v) end
function ldomil.emit_i32(v) __fmt(".i32 %d", v) end
function ldomil.emit_u64(v) __fmt(".u64 %d", v) end
function ldomil.emit_i64(v) __fmt(".i64 %d", v) end
function ldomil.emit_f32(v) __fmt(".f32 %s", v) end
function ldomil.emit_f64(v) __fmt(".f64 %s", v) end
function ldomil.emit_string(str, null_terminated)
  local quoted = string.format("%q", tostring(str))
  if null_terminated then __push(".asciiz " .. quoted) else __push(".ascii " .. quoted) end
end
function ldomil.emit_bytes(t)
  local parts = {}
  for i = 1, #t do parts[i] = string.format("%d", t[i]) end
  __push(".byte " .. table.concat(parts, ", "))
end
function ldomil.define(name, value) __symbols[tostring(name)] = value end
function ldomil.get(name) return __symbols[tostring(name)] end
function ldomil.is_defined(name) return __symbols[tostring(name)] ~= nil end
function ldomil.undefine(name) __symbols[tostring(name)] = nil end
function ldomil.make_unique(prefix)
  __unique = __unique + 1
  return string.format("%s%d", tostring(prefix), __unique)
end
function ldomil.here() return 0 end
function ldomil.include(_) error("ldomil.include is not permitted in the bridge") end
function ldomil.incbin(_) error("ldomil.incbin is not permitted in the bridge") end
"""

_FOOTER = r"""
local keys = {}
for k in pairs(__symbols) do keys[#keys + 1] = k end
table.sort(keys)
for _, k in ipairs(keys) do
  io.write("DOMIL_SYM\t" .. k .. "\t" .. tostring(__symbols[k]) .. "\n")
end
for _, line in ipairs(__emitted) do
  io.write("DOMIL_EMIT\t" .. line .. "\n")
end
"""

_EMIT_RE = re.compile(
    r"""ldomil\.(emit|emit_string|emit_bytes|define)\s*\((.*)\)""",
    re.DOTALL,
)


def _find_lua(engine: Any = None) -> str | None:
    requested = str(engine or "auto").strip()
    if requested and requested not in ("auto", "builtin"):
        return shutil.which(requested)
    for candidate in LUA_CANDIDATES:
        found = shutil.which(candidate)
        if found:
            return found
    return None


def _capture_prelude(captures: Mapping[str, Any]) -> str:
    lines = []
    for name, value in sorted(captures.items()):
        if not name.isidentifier():
            continue
        lines.append(f"_G[{name!r}] = {_lua_literal(value)}")
    return "\n".join(lines)


def _lua_literal(value: Any) -> str:
    if isinstance(value, bool):
        return "true" if value else "false"
    if value is None:
        return "nil"
    if isinstance(value, (int, float)):
        return repr(value)
    return '"' + str(value).replace("\\", "\\\\").replace('"', '\\"') + '"'


def _parse_output(stdout: str) -> tuple[list[str], dict[str, Any]]:
    emitted: list[str] = []
    symbols: dict[str, Any] = {}
    for line in stdout.splitlines():
        if line.startswith("DOMIL_SYM\t"):
            _, _, rest = line.partition("\t")
            name, _, raw = rest.partition("\t")
            symbols[name] = _coerce(raw)
        elif line.startswith("DOMIL_EMIT\t"):
            emitted.append(line.split("\t", 1)[1])
    return emitted, symbols


def _coerce(text: str) -> Any:
    lowered = text.lower()
    if lowered == "true":
        return True
    if lowered == "false":
        return False
    if lowered in ("nil", "null"):
        return None
    try:
        return int(text)
    except ValueError:
        try:
            return float(text)
        except ValueError:
            return text


def _fallback_eval(code: str, captures: Mapping[str, Any]) -> dict[str, Any]:
    """Evaluate the common ``ldomil`` forms without a Lua interpreter."""
    emitted: list[str] = []
    symbols: dict[str, Any] = dict(captures)
    for match in _EMIT_RE.finditer(code):
        method = match.group(1)
        args = [part.strip().strip("'\"") for part in match.group(2).split(",") if part.strip()]
        if method == "define" and len(args) >= 2:
            symbols[args[0]] = _coerce(args[1])
        elif method == "emit":
            emitted.append(" ".join(args))
        elif method == "emit_string" and args:
            quoted = '"' + args[0] + '"'
            emitted.append((".asciiz " if "true" in args[1:] else ".ascii ") + quoted)
        elif method == "emit_bytes":
            emitted.append(".byte " + args[0].strip("{}[]"))
    return {
        "emitted": emitted,
        "symbols": symbols,
        "engine": "builtin",
        "diagnostics": [
            {
                "severity": "warning",
                "code": "lua-unavailable",
                "message": "no Lua interpreter found; used the restricted built-in evaluator",
            }
        ],
    }


def _eval_block(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    request = as_mapping(data)
    code = str(request.get("code", payload.get("code", "")))
    captures = as_mapping(request.get("captures", {}))
    engine = request.get("engine", options.get("engine", "auto"))
    lua = _find_lua(engine)
    if lua is None:
        return _fallback_eval(code, captures)

    timeout_ms = int(request.get("timeout_ms", options.get("timeout_ms", DEFAULT_TIMEOUT_MS)) or DEFAULT_TIMEOUT_MS)
    script = _PRELUDE + "\n" + _capture_prelude(captures) + "\n" + code + "\n" + _FOOTER
    try:
        completed = subprocess.run(
            [lua, "-"],
            input=script,
            text=True,
            capture_output=True,
            timeout=max(1, timeout_ms) / 1000.0,
            check=False,
        )
    except subprocess.TimeoutExpired as exc:
        raise IlkernInputError(f".lua block exceeded {timeout_ms} ms") from exc
    if completed.returncode != 0:
        message = (completed.stderr or completed.stdout or "lua error").strip().splitlines()
        raise IlkernInputError(f".lua block failed: {message[-1] if message else 'unknown error'}")
    emitted, symbols = _parse_output(completed.stdout)
    return {
        "emitted": emitted,
        "symbols": symbols,
        "engine": lua,
        "diagnostics": [],
    }


def _describe_bridge(_data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    engine = _find_lua("auto")
    return {
        "source_kernel": "ilkern.metaprog.lua_bridge",
        "lua_engines": list(LUA_CANDIDATES),
        "engine": engine or "builtin",
        "fallback": "restricted-builtin",
        "feeds": [
            "ilkern.frontend.directive_import",
            "domil.textual.directives",
        ],
    }


KERNEL = make_kernel(
    "ilkern.metaprog.lua_bridge",
    category="metaprog",
    stage="metaprogramming",
    operations=("eval_block", "describe_bridge"),
    input_types=("lua_source", "symbol_table"),
    output_types=("emitted_text", "symbol_table", "diagnostics"),
    description="Evaluate textual .lua metaprogramming blocks against the ldomil library.",
    metadata={"dependencies": ["domil.textual.directives", "third_party/lua"]},
    executor=dispatched(
        {
            "eval_block": _eval_block,
            "describe_bridge": _describe_bridge,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
