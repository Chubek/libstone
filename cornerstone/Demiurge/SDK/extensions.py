"""Isolated extension driver. All plugin files are explicitly selected by the user."""
import json
from pathlib import Path
import runpy
import sys
from demiurge import Registry, native


def lua(value):
    if isinstance(value, str):
        # Decimal escapes have exactly three digits to avoid swallowing a
        # subsequent digit. CCAMR accepts UTF-8 bytes directly.
        escaped = (f'\\{ord(c):03}' if ord(c) < 32 or c in ('"', '\\') else c for c in value)
        return '"' + ''.join(escaped) + '"'
    if isinstance(value, list):
        return "{" + ",".join(map(lua, value)) + "}"
    if isinstance(value, dict):
        return "{" + ",".join(f"[{lua(k)}]={lua(v)}" for k, v in value.items()) + "}"
    if value is None:
        return "nil"
    return json.dumps(value, allow_nan=False)


def process(request):
    action = request["action"]
    key = request["key"]
    payload = request.get("payload")
    registry = Registry()
    scripts = []
    for path in map(Path, request["plugins"]):
        if path.suffix == ".py":
            runpy.run_path(str(path))["register"](registry)
        else:
            scripts.append(path.read_text(encoding="utf8"))

    spec = request["spec"]
    if spec or scripts:
        module = Path(__file__).with_name("ldemiurge.lua").read_text(encoding="utf8")
        code = ["local ldemiurge = (function()", module, "end)()",
                'local function require(n) assert(n=="ldemiurge", "unknown module"); return ldemiurge end']
        for script in scripts:
            code.extend(["do local function install()", script, "end install() end"])
        code.extend(["local function specification()", spec, "end",
                     "local graph = specification()"])

        def invoke():
            call = f"return ldemiurge._invoke({lua(action)},{lua(key)},{lua(payload)},graph)"
            return native("script", "\n".join([*code, call]))

        if action == "prepare":
            data = json.loads(invoke())
            for category in ("libraries", "synthesis", "backends"):
                for name, value in data[category].items():
                    registry.add(category, name, value)
        elif key not in getattr(registry, action):
            return invoke()
    else:
        data = {"source": ""}
    if action == "prepare":
        return json.dumps(dict(source=data["source"], libraries=registry.libraries,
                               synthesis=sorted(registry.synthesis), backends=sorted(registry.backends)))
    result = getattr(registry, action)[key](payload)
    if not isinstance(result, str):
        raise TypeError("expected text from extension")
    return result


if __name__ == "__main__":
    try:
        sys.stdout.buffer.write(process(json.load(sys.stdin)).encode())
    except Exception as error:
        sys.exit(f"Demiurge SDK: {error}")
