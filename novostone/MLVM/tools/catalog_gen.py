#!/usr/bin/env python3
"""Generate the standalone catalog and native coverage manifest.

LANGSYS and ILKERN reference declarations are read statically. BEKERN metadata
comes from the native backend's declarative catalog.
"""
import ast
import argparse
from collections import Counter
from fnmatch import fnmatchcase
import json
import pathlib
import sys

root = pathlib.Path(__file__).resolve().parents[3]
source = root / ".aux/sources-of-truth/langsys"
out = root / "novostone/MLVM/catalog.h"
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--check", action="store_true", help="check for stale generated files")
check = parser.parse_args().check
stale = []


def emit(path, content):
    if check:
        if not path.is_file() or path.read_text(encoding="utf-8") != content:
            stale.append(str(path.relative_to(root)))
    else:
        path.write_text(content, encoding="utf-8")

def c(s):
    return json.dumps(s, ensure_ascii=True)

def literal(node, doc, names=None):
    names = names or {}
    if isinstance(node, ast.Name):
        if node.id == "__doc__":
            return doc or ""
        if node.id in names:
            return names[node.id]
    if isinstance(node, ast.Dict):
        return {literal(k, doc, names): literal(v, doc, names)
                for k, v in zip(node.keys, node.values)}
    if isinstance(node, ast.DictComp) and len(node.generators) == 1:
        generator = node.generators[0]
        if isinstance(generator.target, ast.Name) and not generator.ifs and not generator.is_async:
            result = {}
            for item in ast.literal_eval(generator.iter):
                scope = {**names, generator.target.id: item}
                result[literal(node.key, doc, scope)] = literal(node.value, doc, scope)
            return result
    return ast.literal_eval(node)

records = []
modules = {}
errors = []
seen = set()
ilkern_source = source.with_name("ilkern")
memory_tree = ast.parse((ilkern_source / "memory/_model.py").read_text(encoding="utf-8"))
memory_spec = next(stmt.value for stmt in memory_tree.body
                   if isinstance(stmt, ast.AnnAssign) and
                   isinstance(stmt.target, ast.Name) and stmt.target.id == "KERNEL_SPECS")
memory_specs = {
    ast.literal_eval(stem): {ast.literal_eval(k): ast.literal_eval(v)
                            for k, v in zip(spec.keys, spec.values)
                            if ast.literal_eval(k) != "handlers"}
    for stem, spec in zip(memory_spec.keys, memory_spec.values)
}
paths = (sorted(source.glob("*/*.py")) +
         sorted(ilkern_source.glob("*.py")) +
         sorted(ilkern_source.glob("*/*.py")))
for path in paths:
    is_ilkern = ilkern_source in path.parents
    tree = ast.parse(path.read_text(encoding="utf-8"), filename=str(path))
    for stmt in tree.body:
        if not isinstance(stmt, ast.Assign) or not any(
            isinstance(t, ast.Name) and t.id == "KERNEL" for t in stmt.targets
        ):
            continue
        call = stmt.value
        try:
            if not isinstance(call, ast.Call) or not isinstance(call.func, ast.Name):
                raise ValueError("not a direct call")
            kind = call.func.id
            doc = ast.get_docstring(tree, clean=False)
            if kind == "build":
                name, category, stage, description = (literal(x, doc) for x in call.args)
                data = dict(name=name, category=category, stage=stage, description=description,
                            operations=("validate_input", "normalize", "summarize"),
                            input_types=("ir", "ast", "cfg"), output_types=("normalized", "diagnostics"),
                            executor_source="extra")
            elif kind == "make_memory_kernel" and is_ilkern:
                stem = literal(call.args[0], doc)
                spec = memory_specs[stem]
                data = dict(name=f"ilkern.memory.{stem}", category="memory", stage="runtime-ffi",
                            description=spec["description"], operations=spec["operations"],
                            input_types=("il_module", "heap_model", "allocation_requests"),
                            output_types=("memory_plan", "gc_plan", "ffi_probe"),
                            metadata={"dependencies": ["domlibs.dommemtk", "ctypes"],
                                      "dommemtk_component": spec["header"], "ffi": "ctypes"},
                            executor_source="custom")
            elif kind in ("make_kernel", "make_isl_kernel", "_PollyBridgeKernel", "forward_kernel"):
                data_executor = "custom" if any(kw.arg == "executor" for kw in call.keywords) else "default"
                data = {kw.arg: literal(kw.value, doc) for kw in call.keywords
                        if kw.arg not in ("executor", "handler", "routes") and
                        not (kind == "_PollyBridgeKernel" and kw.arg == "metadata")}
                if call.args:
                    data["name"] = literal(call.args[0], doc)
                data["executor_source"] = data_executor
                if kind == "forward_kernel":
                    routes = literal(next(kw.value for kw in call.keywords if kw.arg == "routes"), doc)
                    data["metadata"] = {
                        "forward": True,
                        "dependencies": sorted({target for target, _ in routes.values()}),
                        "routes": {op: {"kernel": target, "operation": target_op}
                                   for op, (target, target_op) in sorted(routes.items())},
                    }
                    data["executor_source"] = "forward"
                if kind == "make_isl_kernel":
                    data["category"] = "polyhedral"
                    data.setdefault("stage", "analysis")
                    data.setdefault("metadata", {}).setdefault("backend", "islpy")
                    data["complexity_override"] = "ISL-dependent"
                    data["contract_backend"] = "islpy"
                    data["executor_source"] = "isl"
                if kind == "_PollyBridgeKernel":
                    data["executor_source"] = "custom"
                    data["metadata"] = {"backend_family": "polly", "optional_dependency": "polly",
                                        "required_dependency": "islpy", "interop": {"format": "isl"}}
            else:
                raise ValueError("unsupported factory " + kind)
            for key in ("operations", "input_types", "output_types"):
                data[key] = list(dict.fromkeys(x.strip() for x in data[key] if x.strip()))
            layer = "ilkern" if is_ilkern else "langsys"
            data["description"] = data["description"].strip() or f"{data['name']} {layer} kernel"
            data["declaration"] = path.relative_to(root).as_posix()
            if data["name"] in seen:
                raise ValueError(f"duplicate kernel {data['name']}")
            seen.add(data["name"])
            if is_ilkern:
                data["complexity_override"] = data.get("metadata", {}).get("contract", {}).get("complexity", "O(n)")
            group = "ilkern" if is_ilkern else path.parent.name
            module = (f"{path.parent.name}_{path.stem}"
                      if is_ilkern and path.parent != ilkern_source else path.stem)
            modules.setdefault(group, []).append((module, len(records)))
            records.append(data)
        except (ValueError, TypeError, KeyError, IndexError) as exc:
            errors.append(f"{path.relative_to(source.parent)}: {exc}")

if errors:
    sys.exit("\n".join(errors))

# The source contracts still publish the original ID. Keep it as an alias
# while giving new builds and clients the provider-independent contract.
script_bridge = next(entry for entry in records if entry["name"] == "ilkern.metaprog.lua_bridge")
script_bridge["metadata"] = {"dependencies": ["tourchstone/extens1bl"]}
script_bridge["description"] = "Compatibility name for Extens1bl metaprogramming (includes the CCAMR ldomil wrapper)."
directive_import = next(entry for entry in records if entry["name"] == "ilkern.frontend.directive_import")
directive_import["description"] = "Scan or expand supported DOMIL directives and Extens1bl script blocks."
directive_import["metadata"] = {"dependencies": ["ilkern.metaprog.script_bridge"]}

bekern_source = out.parent / "backend/catalog.json"
bekern_catalog = json.loads(bekern_source.read_text(encoding="utf-8"))
for module, record in sorted(bekern_catalog["kernels"].items()):
    name = record["name"]
    if name in seen:
        sys.exit(f"{bekern_source}: duplicate kernel {name}")
    seen.add(name)
    if "architecture" in record:
        architecture = record.pop("architecture")
        record["metadata"]["architecture"] = bekern_catalog["architectures"][architecture]
    record["complexity_override"] = record["metadata"]["contract"]["complexity"]
    record["executor_source"] = "native"
    record["declaration"] = bekern_source.relative_to(root).as_posix()
    modules.setdefault("bekern", []).append((module, len(records)))
    records.append(record)

if "bekern" not in modules:
    sys.exit(f"{bekern_source}: no BEKERN declarations found")

modules["ilkern"].append(("metaprog_script_bridge", len(records)))
records.append({
    **script_bridge,
    "name": "ilkern.metaprog.script_bridge",
    "description": "Evaluate a trusted metaprogram with the Extens1bl registry and collect symbols and emitted text.",
    "declaration": "novostone/MLVM/runtime/metaprogramming.cpp",
    "input_types": ["script_source", "script_language", "symbol_table"],
})


def coverage_manifest():
    statuses = {
        "implemented": "Native operation with source evidence; coverage does not imply full reference parity.",
        "limited": "Native operation with an explicit restriction or approximation.",
        "structural": "Generic record processing, with no domain-specific semantics.",
        "metadata": "Catalog description or selection; does not execute target semantics.",
        "optional": "Evidenced operation requires the stated build or runtime dependency.",
        "unavailable": "Advertised operation has no native implementation.",
        "unverified": "No operation-specific coverage determination is recorded.",
    }
    catalog = {entry["name"]: entry for entry in records}
    evidence_path = out.parent / "tools/coverage_evidence.json"
    evidence = {}
    for rule in json.loads(evidence_path.read_text(encoding="utf-8")):
        if rule["status"] not in statuses:
            raise ValueError(f"{evidence_path}: unknown status {rule['status']}")
        if rule["status"] == "optional" and not rule.get("requires"):
            raise ValueError(f"{evidence_path}: optional evidence requires a dependency")
        if not (root / rule["evidence"]).is_file():
            raise ValueError(f"{evidence_path}: missing evidence {rule['evidence']}")
        selectors = rule["kernels"] if "kernels" in rule else [rule["kernel"]]
        for selector in selectors:
            kernels = [name for name in catalog if fnmatchcase(name, selector)]
            if not kernels:
                raise ValueError(f"{evidence_path}: no kernel matches {selector}")
            for kernel in kernels:
                declared = catalog[kernel]["operations"]
                for operation in declared if rule["operations"] == "*" else rule["operations"]:
                    key = kernel, operation
                    if operation not in declared or key in evidence:
                        raise ValueError(f"{evidence_path}: undeclared or duplicate operation {kernel}/{operation}")
                    evidence[key] = {field: rule[field] for field in ("status", "evidence", "note", "requires")
                                     if field in rule}

    def coverage(kernel, operation, parents=()):
        key = kernel, operation
        entry = catalog[kernel]
        source = entry["executor_source"]
        if key in parents or operation not in entry["operations"]:
            raise ValueError(f"invalid or cyclic coverage route: {key}")
        if source == "forward":
            route = entry["metadata"]["routes"][operation]
            target = route["kernel"].removeprefix("domainlet.")
            if target not in catalog:
                return {"status": "unavailable", "route": route,
                        "note": "The target is not in the native catalog."}
            result = coverage(target, route["operation"], (*parents, key))
            return {**result, "route": route}
        if key in evidence:
            return evidence[key]
        if source == "extra" or (source == "default" and operation == "summarize"):
            return {"status": "structural", "evidence": "novostone/MLVM/kernel.h"}
        if source == "default" and operation in ("build_cfg", "split_blocks"):
            return {"status": "limited", "evidence": "novostone/MLVM/kernel.h",
                    "note": "Linear instruction-to-node projection; no branch or label analysis."}
        if source == "default":
            return {"status": "unavailable", "evidence": "novostone/MLVM/kernel.h",
                    "note": "No registered executor for this declarative operation."}
        return {"status": "unverified"}

    rows = []
    for name, entry in sorted(catalog.items()):
        for operation in entry["operations"]:
            rows.append({"kernel": name, "operation": operation,
                         "backend": name.split(".", 1)[0], "domain": entry["category"],
                         "declaration": entry["declaration"], **coverage(name, operation)})
    counts = dict(sorted(Counter(row["status"] for row in rows).items()))
    metadata = {"schema_version": 1, "scope": "Advertised MLVM catalog operations.",
                "status_definitions": statuses, "counts": counts}
    return (json.dumps(metadata, indent=2).removesuffix("\n}") + ',\n  "operations": [\n' +
            ",\n".join("    " + json.dumps(row) for row in rows) + "\n  ]\n}\n")


header = r'''/* Generated by tools/catalog_gen.py; declarative metadata, not execution. */
#ifndef MLVM_CATALOG_H
#define MLVM_CATALOG_H
#include <stddef.h>
#include <string.h>
#include "kernel.h"
#include "concurrency/execute.h"
#include "interp/execute.h"
#include "runtime/execute.h"
#include "support/execute.h"

typedef struct {
    const char *name, *category, *stage, *description;
    const char *const *operations; size_t operation_count;
    const char *const *input_types; size_t input_count;
    const char *const *output_types; size_t output_count;
    /* Source metadata as JSON; may include an explicit contract. */
    const char *metadata_json, *complexity_override, *contract_backend;
    /* Execution path: default, extra, custom, isl, forward, or native. */
    const char *executor_source;
} mlvm_catalog_entry;

/* Ordered substring matching is intentional: it matches _catalog.py, not
   an assessment of an implementation's actual complexity. */
static inline const char *mlvm_contract_complexity(const char *name,
        const char *const *operations, size_t count) {
    static const char *const tokens[] = {"parse","lex","fold","propagate",
        "resolve","infer","build","dominator","loop","eliminate","inline",
        "unroll","rewrite","analy","validate","emit"};
    static const char *const values[] = {"O(n)","O(n)","O(n)","O(n)",
        "O(n)","O(n·α(n))","O(V+E)","O(V·E)","O(V+E)","O(V+E)",
        "O(n)","O(n·k)","O(n·r)","O(V+E)","O(n)","O(n)"};
    const char *stem = name ? strrchr(name, '.') : NULL;
    size_t i, j;
    stem = stem ? stem + 1 : (name ? name : "");
    for (i = 0; i < sizeof(tokens)/sizeof(tokens[0]); ++i) {
        if (strstr(stem, tokens[i])) return values[i];
        for (j = 0; operations && j < count; ++j)
            if (operations[j] && strstr(operations[j], tokens[i])) return values[i];
    }
    return "O(n)";
}

/* Returns required bytes including NUL; truncates safely when capacity is small. */
static inline size_t mlvm_contract_algorithm(const char *name, char *out, size_t capacity) {
    const char *s = name ? strrchr(name, '.') : NULL;
    size_t i, n;
    s = s ? s + 1 : (name ? name : "");
    n = strlen(s);
    if (out && capacity) {
        for (i = 0; i < n && i + 1 < capacity; ++i)
            out[i] = s[i] == '_' ? ' ' : s[i];
        out[i] = '\0';
    }
    return n + 1;
}

#define MLVM_CONTRACT_DETERMINISTIC 1
#define MLVM_CONTRACT_OPERATION_PURE 1
#define MLVM_CONTRACT_OPERATION_FAILURE "diagnostics"
#define MLVM_CONTRACT_INVARIANT_1 "input and output types match the advertised contract"
#define MLVM_CONTRACT_INVARIANT_2 "diagnostics are structured and do not mutate the input"
#define MLVM_ADVERTISEMENT_VERSION "1.0.0"
#define MLVM_ADVERTISEMENT_MEMORY_MB 64
#define MLVM_ADVERTISEMENT_COMPUTE_INTENSITY "medium"

'''
parts = [header]
for i, r in enumerate(records):
    for key in ("operations", "input_types", "output_types"):
        vals = r[key]
        # A sentinel also makes empty lists valid ISO C.
        parts.append(f"static const char *const mlvm_cat_{i}_{key}[] = "
                     + "{" + ", ".join([*(c(v) for v in vals), "NULL"]) + "};\n")
parts.append("\nstatic const mlvm_catalog_entry mlvm_catalog[] = {\n")
for i, r in enumerate(records):
    scalars = ", ".join(c(r[k]) for k in ("name", "category", "stage", "description"))
    arrays = ", ".join(f"mlvm_cat_{i}_{k}, {len(r[k])}" for k in ("operations", "input_types", "output_types"))
    meta = json.dumps(r.get("metadata", {}), ensure_ascii=True, separators=(",", ":"))
    override = c(r["complexity_override"]) if "complexity_override" in r else "NULL"
    backend = c(r["contract_backend"]) if "contract_backend" in r else "NULL"
    parts.append(f"    {{{scalars}, {arrays}, {c(meta)}, {override}, {backend}, {c(r['executor_source'])}}},\n")
parts.append(r'''};
#define MLVM_CATALOG_COUNT (sizeof(mlvm_catalog)/sizeof(mlvm_catalog[0]))
static inline const mlvm_catalog_entry *mlvm_catalog_find(const char *name) {
    size_t i;
    if (!name) return NULL;
    for (i = 0; i < MLVM_CATALOG_COUNT; ++i)
        if (!strcmp(mlvm_catalog[i].name, name)) return &mlvm_catalog[i];
    return NULL;
}
static inline int mlvm_catalog_advertises(const mlvm_catalog_entry *entry, const char *operation) {
    size_t i;
    if (!entry || !operation) return 0;
    for (i = 0; i < entry->operation_count; ++i)
        if (!strcmp(entry->operations[i], operation)) return 1;
    return 0;
}
static inline const char *mlvm_catalog_complexity(const mlvm_catalog_entry *entry) {
    if (!entry) return NULL;
    return entry->complexity_override ? entry->complexity_override :
        mlvm_contract_complexity(entry->name, entry->operations, entry->operation_count);
}
/* The returned tree is caller-owned.  Contract construction mirrors
   make_kernel; generated source metadata is overlaid by the function below. */
static inline mlvm_k_value *mlvm_catalog_base_metadata(const mlvm_catalog_entry *e) {
    mlvm_k_value *m = NULL, *contract = NULL, *ops = NULL, *inv = NULL;
    mlvm_k_value *item = NULL;
    char *algorithm = NULL;
    size_t i, n;
    if (!e) return NULL;
    m = mlvm_k_new(MLVM_K_OBJECT); contract = mlvm_k_new(MLVM_K_OBJECT);
    ops = mlvm_k_new(MLVM_K_OBJECT); inv = mlvm_k_new(MLVM_K_ARRAY);
    n = mlvm_contract_algorithm(e->name, NULL, 0);
    algorithm = (char *)malloc(n);
    if (!m || !contract || !ops || !inv || !algorithm) goto fail;
    mlvm_contract_algorithm(e->name, algorithm, n);
    if (!mlvm_k_put(contract, "algorithm", mlvm_k_string(algorithm)) ||
        !mlvm_k_put(contract, "complexity", mlvm_k_string(mlvm_catalog_complexity(e))) ||
        !mlvm_k_put(contract, "deterministic", mlvm_k_bool(1))) goto fail;
    if (!strncmp(e->name, "ilkern.", 7)) {
        if (!mlvm_k_push(inv, mlvm_k_string("the ILKERN JSON module shape remains language-neutral")) ||
            !mlvm_k_push(inv, mlvm_k_string("every transformation preserves source locations when present")) ||
            !mlvm_k_push(inv, mlvm_k_string("composable kernels can be reordered without changing declared contracts")))
            goto fail;
    } else if (!mlvm_k_push(inv, mlvm_k_string(MLVM_CONTRACT_INVARIANT_1)) ||
               !mlvm_k_push(inv, mlvm_k_string(MLVM_CONTRACT_INVARIANT_2))) goto fail;
    if (e->contract_backend &&
        !mlvm_k_put(contract, "backend", mlvm_k_string(e->contract_backend))) goto fail;
    for (i = 0; i < e->operation_count; ++i) {
        item = mlvm_k_new(MLVM_K_OBJECT);
        if (!item || !mlvm_k_put(item, "name", mlvm_k_string(e->operations[i])) ||
            !mlvm_k_put(item, "pure", mlvm_k_bool(1)) ||
            !mlvm_k_put(item, "failure", mlvm_k_string(MLVM_CONTRACT_OPERATION_FAILURE))) goto fail;
        if (!mlvm_k_object_set(ops, e->operations[i], item)) goto fail;
        item = NULL;
    }
    if (!mlvm_k_object_set(contract, "operation_contracts", ops)) goto fail;
    ops = NULL;
    if (!mlvm_k_object_set(contract, "invariants", inv)) goto fail;
    inv = NULL;
    if (!mlvm_k_object_set(m, "contract", contract)) goto fail;
    contract = NULL;
    free(algorithm); return m;
fail:
    free(algorithm); mlvm_k_free(item); mlvm_k_free(inv);
    mlvm_k_free(ops); mlvm_k_free(contract); mlvm_k_free(m); return NULL;
}
''')

def emit_metadata(value, parent, key, counter, on_failure="goto fail"):
    """Emit owned-tree construction, attaching containers before their children."""
    if isinstance(value, dict):
        ctor = "mlvm_k_new(MLVM_K_OBJECT)"
    elif isinstance(value, list):
        ctor = "mlvm_k_new(MLVM_K_ARRAY)"
    elif value is None:
        ctor = "mlvm_k_new(MLVM_K_NULL)"
    elif isinstance(value, bool):
        ctor = f"mlvm_k_bool({int(value)})"
    elif isinstance(value, str):
        ctor = f"mlvm_k_string({c(value)})"
    elif isinstance(value, int):
        ctor = f"mlvm_k_integer({value})"
    elif isinstance(value, float):
        ctor = f"mlvm_k_number({value!r})"
    else:
        raise ValueError(f"unsupported metadata value: {value!r}")
    put = (f"mlvm_k_push({parent}, {ctor})" if key is None else
           f"mlvm_k_put({parent}, {c(key)}, {ctor})")
    lines = [f"        if (!{put}) {on_failure};\n"]
    if isinstance(value, (dict, list)) and value:
        counter[0] += 1
        name = f"node{counter[0]}"
        access = (f"{parent}->as.array.items[{parent}->as.array.len - 1]" if key is None else
                  f"(mlvm_k_value *)mlvm_k_get({parent}, {c(key)})")
        lines.append(f"        mlvm_k_value *{name} = {access};\n")
        children = value.items() if isinstance(value, dict) else ((None, v) for v in value)
        for k, v in children:
            lines.extend(emit_metadata(v, name, k, counter, on_failure))
    return lines

architectures = {}
for record in records:
    architecture = record.get("metadata", {}).get("architecture")
    if record["executor_source"] != "native" or architecture is None:
        continue
    key = json.dumps(architecture, sort_keys=True)
    if key not in architectures:
        index = len(architectures)
        helper = f"mlvm_catalog_bekern_architecture_{index}"
        architectures[key] = helper
        parts.append(f"\nstatic inline int {helper}(mlvm_k_value *m) {{\n")
        parts.extend(emit_metadata(architecture, "m", "architecture", [0], "return 0"))
        parts.append("    return 1;\n}\n")

parts.append(r'''/* Metadata is reconstructed from the same literals as metadata_json. */
static inline mlvm_k_value *mlvm_catalog_metadata(const mlvm_catalog_entry *entry) {
    size_t i;
    mlvm_k_value *m;
    for (i = 0; i < MLVM_CATALOG_COUNT; ++i)
        if (entry == &mlvm_catalog[i]) break;
    if (i == MLVM_CATALOG_COUNT) return NULL;
    m = !strcmp(entry->executor_source, "native") ? mlvm_k_new(MLVM_K_OBJECT) :
         mlvm_catalog_base_metadata(entry);
    if (!m) return NULL;
''')
for i, r in enumerate(records):
    metadata = r.get("metadata", {})
    if metadata:
        parts.append(f"    if (entry == &mlvm_catalog[{i}]) {{\n")
        counter = [0]
        for key, value in metadata.items():
            if key == "architecture" and r["executor_source"] == "native" and value is not None:
                helper = architectures[json.dumps(value, sort_keys=True)]
                parts.append(f"        if (!{helper}(m)) goto fail;\n")
            else:
                parts.extend(emit_metadata(value, "m", key, counter))
        parts.append("    }\n")
parts.append(r'''    return m;
fail: mlvm_k_free(m); return NULL;
}

static inline mlvm_k_value *mlvm_catalog_execute_langsys(const char *operation,
        const mlvm_k_value *payload, const mlvm_k_value *options,
        void *context, const char **error) {
    const char *name = ((const mlvm_catalog_entry *)context)->name;
    mlvm_k_executor execute = mlvm_interp_executor_for(name, operation);
    if (!execute) execute = mlvm_runtime_executor_for(name, operation);
    if (!execute) execute = mlvm_concurrency_executor_for(name, operation);
    if (!execute) execute = mlvm_support_executor_for(name, operation);
    if (execute) return execute(operation, payload, options, NULL, error);
    return mlvm_k_structural(operation, payload, error);
}

/* out borrows entry and *metadata; the caller frees *metadata after all runs.
   Custom/ISL/native implementations require an explicit executor; never use the
   generic fallback as a substitute for one. Unknown execution paths fail. */
static inline int mlvm_catalog_kernel(const mlvm_catalog_entry *entry,
        mlvm_k_executor executor, void *context, mlvm_kernel *out,
        mlvm_k_value **metadata) {
    mlvm_k_value *m;
    mlvm_k_executor selected = executor;
    if (!entry || !out || !metadata || !entry->executor_source) return 0;
    *metadata = NULL;
    if (!selected) {
        if (!strcmp(entry->executor_source, "extra")) selected = mlvm_k_extra;
        else if (!strncmp(entry->name, "ilkern.", 7) ||
                 strcmp(entry->executor_source, "default")) return 0;
        else {
            selected = mlvm_catalog_execute_langsys;
            context = (void *)entry;
        }
    }
    m = mlvm_catalog_metadata(entry);
    if (!m) return 0;
    out->name = entry->name; out->category = entry->category;
    out->stage = entry->stage; out->description = entry->description;
    out->operations = entry->operations; out->operation_count = entry->operation_count;
    out->input_types = entry->input_types; out->input_count = entry->input_count;
    out->output_types = entry->output_types; out->output_count = entry->output_count;
    out->metadata = m; out->executor = selected; out->context = context;
    *metadata = m; return 1;
}

/* Obtain an advertisement without requiring an execution backend. */
static inline mlvm_k_value *mlvm_catalog_advertisement(const mlvm_catalog_entry *entry)
{
    mlvm_k_value *metadata = mlvm_catalog_metadata(entry);
    mlvm_k_value *advertisement;
    if (!metadata) return NULL;
    mlvm_kernel kernel = {
        entry->name, entry->category, entry->stage, entry->description,
        entry->operations, entry->operation_count,
        entry->input_types, entry->input_count,
        entry->output_types, entry->output_count,
        metadata, NULL, NULL
    };
    advertisement = mlvm_kernel_advertisement(&kernel);
    mlvm_k_free(metadata);
    return advertisement;
}
#endif
''')
emit(out, "".join(parts))

for category, entries in modules.items():
    guard = f"MLVM_{category.upper()}_MODULES_H"
    parts = [
        "/* Generated by tools/catalog_gen.py; kernel declarations. */\n",
        f"#ifndef {guard}\n#define {guard}\n\n",
        '#include "../catalog.h"\n',
    ]
    for module, index in entries:
        parts.append(
            f"\nstatic inline const mlvm_catalog_entry *mlvm_{category}_{module}_entry(void)\n"
            f"{{\n    return &mlvm_catalog[{index}];\n}}\n"
        )
    parts.append("\n#endif\n")
    destination = out.parent / {
        "bekern": "backend/native_modules.h",
        "ilkern": "ir/compiler_modules.h",
    }.get(category, f"{category}/modules.h")
    if not check:
        destination.parent.mkdir(exist_ok=True)
    emit(destination, "".join(parts))

emit(out.parent / "coverage.json", coverage_manifest())
if stale:
    sys.exit("stale generated files: " + ", ".join(stale))
print(f"{'checked' if check else 'generated'} {len(records)} advertisements and operation coverage",
      file=sys.stderr)
