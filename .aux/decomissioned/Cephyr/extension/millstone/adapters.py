"""Generate typed C++ adapters from trusted Millstone binding descriptors."""
import json
import re
import tomllib



def identifier(value):
    if not isinstance(value, str) or not re.fullmatch(r"[a-zA-Z_]\w*", value, re.ASCII):
        raise ValueError(f"invalid binding identifier {value!r}")
    return value


def read_binding(directory, name):
    identifier(name)
    data = tomllib.loads((directory / f"{name}.toml").read_text())
    k = data["kernel"]
    identifier(k["type"])
    if k["name"] != name or k["ownership"] != "managed":
        raise ValueError(f"inconsistent kernel descriptor for {name}")
    if not isinstance(k.get("pointer", False), bool):
        raise ValueError(f"invalid pointer flag for {name}")
    for field in ("init", "destroy", "size"):
        if not isinstance(k[field], str) or not k[field].strip():
            raise ValueError(f"missing {field} for {name}")
    for op, spec in data["operations"].items():
        if identifier(op) in ("New", "Destroy", "Size"):
            raise ValueError(f"reserved operation {op}")
        args = spec["arguments"]
        if args not in (["handle"], ["handle", "i64"], ["handle", "i64", "i64"]):
            raise ValueError(f"invalid arguments for {name}.{op}")
        if spec["returns"] not in ("void", "i64") or not spec["body"].strip():
            raise ValueError(f"invalid operation {name}.{op}")
    return data


def generate_adapters(profile, bindings, out):
    classes, registry, metadata = [], [], {}
    for data in bindings:
        k, ops = data["kernel"], data["operations"]
        name = k["name"]
        cls = "Adapter_" + name
        entries = [('New', [], 'handle'), ('Destroy', ['handle'], 'void'),
                   ('Size', ['handle'], 'i64')]
        cases = []
        for op, spec in ops.items():
            entries.append((op, spec["arguments"], spec["returns"]))
            tail = "return 0;" if spec["returns"] == "void" else ""
            cases.append(f'if (op == "{op}") {{ {spec["body"]}\n{tail} }}')
        metadata[name] = dict(type=k["type"], ownership=k["ownership"],
                              operations=[dict(name=n, arguments=a, returns=r) for n,a,r in entries])
        body = f"""
    {k['type']} {'*' if k.get('pointer') else ''}self{{}};
    {k.get('state', '')}
    explicit {cls}(const BindingLibrary &lib) : Object("{name}") {{
        (void)lib;
        {k['init']}
    }}
    ~{cls}() override {{ {k['destroy']} }}
    Word apply(std::string_view op, Word x, Word y) override {{
        (void)x; (void)y;
        if (op == "Size") return {k['size']};
        {chr(10).join(cases)}
        throw std::invalid_argument("unknown operation");
    }}
"""
        symbols = sorted(set(re.findall(r"\b(mulib_\w+)\s*\(", body)))
        metadata[name]["symbols"] = symbols
        fields = []
        for symbol in symbols:
            fields.append(f'decltype(&::{symbol}) fn_{symbol};')
            body = re.sub(rf"\b{symbol}(?=\s*\()", 'fn_' + symbol, body)
        init = ', '.join(f'fn_{s}(BIND_SYMBOL(lib, {s}))' for s in symbols)
        if init:
            body = body.replace(f'Object("{name}")', f'Object("{name}"), {init}')
        classes.append(f"struct {cls} final : Object {{\n" + "\n".join(fields) + body + "};")
        registry.append(f'if (type == "{name}") {{')
        registry.append(f'    factory = make_object<{cls}>;')
        for op, args, result in entries:
            registry.append(f'    add("{op}", {len(args)}, CEPHYR_{result.upper()});')
        registry.append("    return;\n}")
    projection = [f'#include "{profile}.h"']
    for name, binding in metadata.items():
        projection.extend([f'#pragma cephyr millstone_export {name}',
                           f'#pragma cephyr millstone_handle {binding["type"]}',
                           f'typedef {binding["type"]} cephyr_handle_{name};',
                           f'void cephyr_bind_{name}(void) {{'])
        projection.extend(f'    (void)&{symbol};' for symbol in binding["symbols"])
        projection.append('}')
    (out / f"{profile}_bindings.c").write_text("\n".join(projection) + "\n")
    (out / "adapters.inc").write_text("\n".join(classes) + "\n")
    (out / "registry.inc").write_text("\n".join(registry) + "\n")
    (out / f"{profile}.json").write_text(json.dumps(metadata, indent=2) + "\n")
