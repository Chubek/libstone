"""Loading and validation of target descriptions (``*.t``) and paradigm
interfaces (``ti/*.ti``). See docs/adapter.md sections 3 and 4.

Validation is self-contained: it does not require the optional ``jsonschema``
package, but uses it (when installed) to also check the JSON Schema file.
"""

import json
import os
import pathlib
import re

from .amir import KNOWN_KEYS

_ROOT = pathlib.Path(__file__).resolve().parents[2]  # .../cornerstone/Amalgam8
DEFAULT_TARGETS_DIR = _ROOT / "targets"
SCHEMA_NAME = "target.schema.json@v1"

PARADIGMS = frozenset({"imperative", "functional", "dataflow", "category", "comblogic"})
KERNEL_PARADIGM = "Kernel"
KERNEL_STANDARDS = frozenset({"c89", "c99", "c11"})
KERNEL_INTERFACE = "stdin-bytes-stdout-u32-v1"
KERNEL_RUNTIME_FORM = "Domainlet"

DECL_TEMPLATE_KEYS = frozenset({
    "constant", "alias", "record", "enum", "function", "variable",
    "external", "raw_c", "raw_cpp", "param", "field", "enumerator",
})
STMT_TEMPLATE_KEYS = frozenset({"block", "local", "assign", "branch", "loop", "return", "expression", "opaque"})
EXPR_TEMPLATE_KEYS = frozenset({"name", "number", "string", "call", "unary", "binary", "field", "ptr_field", "index", "opaque"})
FORMAT_KEYS = frozenset({
    "indent", "statement_end", "param_sep", "arg_sep", "field_sep", "case_sep",
    "stmt_sep", "decl_sep", "comment", "decl_prefix", "init_prefix", "else_kw",
    "member", "ptr_member", "block_open", "block_close", "block_colon",
})
IDENTIFIER_KEYS = frozenset({"style", "reserved", "escape", "prefix"})
TYPES_KEYS = frozenset({"named", "pointer", "array", "function", "opaque", "default", "qualifiers"})
LITERALS_KEYS = frozenset({"true", "false", "null"})
TOP_KEYS = frozenset({"id", "schema", "display", "paradigm", "extension", "kind"})
RENDERER_KEYS = frozenset({
    "identifier", "operators", "literals", "types", "format", "declarations",
    "statements", "expressions", "preamble", "postamble", "entry",
})
NATIVE_PIPELINE_KEYS = frozenset({"id", "source_standard", "interface_format", "runtime_form"})
KERNEL_PROFILE_KEYS = frozenset({"specification", "c_standards", "interface_format", "runtime_form"})

_PLACEHOLDER = re.compile(r"\{([A-Za-z_][A-Za-z0-9_]*)\}")


class TargetError(ValueError):
    pass


class Target:
    def __init__(self, data, path):
        self.data = data
        self.path = pathlib.Path(path)
        self.id = data["id"]

    def __repr__(self):
        return f"Target({self.id!r})"


class Paradigm:
    def __init__(self, data, path):
        self.data = data
        self.path = pathlib.Path(path)
        self.id = data["id"]

    def __repr__(self):
        return f"Paradigm({self.id!r})"


def default_targets_dir():
    override = os.environ.get("AM8_TARGETS")
    return pathlib.Path(override) if override else DEFAULT_TARGETS_DIR


def default_schema_path(targets_dir=None):
    return (targets_dir or default_targets_dir()) / SCHEMA_NAME


def list_targets(targets_dir=None):
    d = targets_dir or default_targets_dir()
    return sorted(p.stem for p in d.glob("*.t"))


def list_paradigms(targets_dir=None):
    d = targets_dir or default_targets_dir()
    ti = d / "ti"
    return sorted(p.stem for p in ti.glob("*.ti"))


def _load_json(path):
    try:
        return json.loads(pathlib.Path(path).read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise TargetError(f"cannot load {path}: {exc}") from exc


def _missing(keys, obj, where, problems):
    for key in sorted(keys - set(obj)):
        problems.append(f"{where}: missing key {key!r}")


def _template_placeholders(value, where, problems):
    if not isinstance(value, str):
        problems.append(f"{where}: template must be a string")
        return
    for match in _PLACEHOLDER.finditer(value):
        key = match.group(1)
        if key not in KNOWN_KEYS:
            problems.append(f"{where}: unknown placeholder {{{key}}}")


def _validate_kernel_interface(obj, where, key, problems):
    values = obj.get(key)
    if (not isinstance(values, list) or not values
            or any(not isinstance(value, str) or value not in KERNEL_STANDARDS for value in values)
            or len(values) != len(set(values))):
        problems.append(f"{where}: {key} must list unique c89, c99 or c11 modes")
    if obj.get("interface_format") != KERNEL_INTERFACE:
        problems.append(f"{where}: unsupported native interface_format")
    if obj.get("runtime_form") != KERNEL_RUNTIME_FORM:
        problems.append(f"{where}: unsupported native runtime_form")


def _schema_problems(obj, schema, problems):
    if schema is not None:
        try:
            import jsonschema  # type: ignore
            validator = jsonschema.Draft7Validator(schema)
            for err in sorted(validator.iter_errors(obj), key=lambda e: list(e.path)):
                loc = "/".join(str(p) for p in err.path) or "(root)"
                problems.append(f"schema:{loc}: {err.message}")
        except ImportError:
            pass


def validate_target(obj, schema=None, stem=None):
    """Return a list of problems (empty means valid)."""
    problems = []
    if not isinstance(obj, dict):
        return ["target: must be an object"]
    _missing(TOP_KEYS, obj, "target", problems)
    if "schema" in obj and (type(obj["schema"]) is not int or obj["schema"] != 1):
        problems.append("target: 'schema' must be 1")
    if stem is not None and obj.get("id") != stem:
        problems.append(f"target: id {obj.get('id')!r} does not match file stem {stem!r}")
    hints = obj.get("hints", [])
    if not isinstance(hints, list):
        problems.append("target: hints must be a list")
    else:
        for hint in hints:
            if not isinstance(hint, str) or hint not in PARADIGMS:
                problems.append(f"target: invalid hint paradigm {hint!r}")
    profiles = obj.get("semantic_profiles", [])
    if (not isinstance(profiles, list)
            or any(not isinstance(p, str) or re.fullmatch(r"[a-z][a-z0-9-]*", p) is None
                   for p in profiles)
            or len(profiles) != len(set(profiles))):
        problems.append("target: semantic_profiles must be a list of unique profile ids")
    if obj.get("kind") == "native-bridge":
        if obj.get("paradigm") != KERNEL_PARADIGM or obj.get("extension") != ".tly":
            problems.append("target: native-bridge requires the Kernel paradigm and .tly bindings")
        if profiles != ["kernel-aot"]:
            problems.append("target: native-bridge requires exactly the kernel-aot profile")
        for key in sorted(set(obj) - TOP_KEYS - {"hints", "notes", "semantic_profiles", "native_pipeline"}):
            problems.append(f"target: {key!r} is not valid for a native bridge")
        pipeline = obj.get("native_pipeline")
        if not isinstance(pipeline, dict):
            problems.append("target: native-bridge requires a native_pipeline object")
        else:
            _missing(NATIVE_PIPELINE_KEYS, pipeline, "native_pipeline", problems)
            for key in sorted(set(pipeline) - NATIVE_PIPELINE_KEYS):
                problems.append(f"native_pipeline: unknown key {key!r}")
            if pipeline.get("id") != "kernel-aot":
                problems.append("native_pipeline: id must be kernel-aot")
            _validate_kernel_interface(pipeline, "native_pipeline", "source_standard", problems)
        _schema_problems(obj, schema, problems)
        return problems

    _missing(RENDERER_KEYS, obj, "target", problems)
    paradigm = obj.get("paradigm")
    if not isinstance(paradigm, str) or paradigm not in PARADIGMS:
        problems.append(f"target: invalid renderer paradigm {paradigm!r}")
    if "native_pipeline" in obj:
        problems.append("target: native_pipeline is only valid for a native bridge")
    if obj.get("kind") not in ("compiled", "interpreted"):
        problems.append("target: invalid kind")
    if not str(obj.get("extension", "")).startswith("."):
        problems.append("target: 'extension' must start with a dot")
    if isinstance(obj.get("identifier"), dict):
        _missing(IDENTIFIER_KEYS, obj["identifier"], "identifier", problems)
        if obj["identifier"].get("style") not in ("verbatim", "snake_case", "lowerCamel", "UpperCamel"):
            problems.append("target: invalid identifier.style")
    if isinstance(obj.get("literals"), dict):
        _missing(LITERALS_KEYS, obj["literals"], "literals", problems)
    if isinstance(obj.get("types"), dict):
        _missing(TYPES_KEYS, obj["types"], "types", problems)
    if isinstance(obj.get("format"), dict):
        _missing(FORMAT_KEYS, obj["format"], "format", problems)
    if not isinstance(obj.get("operators"), dict) or not obj.get("operators"):
        problems.append("target: 'operators' must be a non-empty object")

    for section, required in (("declarations", DECL_TEMPLATE_KEYS),
                              ("statements", STMT_TEMPLATE_KEYS),
                              ("expressions", EXPR_TEMPLATE_KEYS)):
        table = obj.get(section)
        if not isinstance(table, dict):
            problems.append(f"target: '{section}' must be an object")
            continue
        _missing(required, table, section, problems)
        for key, template in table.items():
            _template_placeholders(template, f"{section}.{key}", problems)
    # Scalar templates (types/preamble/postamble/entry) are checked too.
    types = obj.get("types", {})
    if isinstance(types, dict):
        for key in ("pointer", "array", "function", "opaque", "default"):
            if key in types:
                _template_placeholders(types[key], f"types.{key}", problems)
    for key in ("preamble", "postamble", "entry"):
        if key in obj:
            _template_placeholders(obj[key], key, problems)

    # Optional full JSON Schema validation.
    _schema_problems(obj, schema, problems)
    return problems


def validate_paradigm(obj, stem=None):
    problems = []
    if not isinstance(obj, dict):
        return ["paradigm: must be an object"]
    required = {"id", "display", "description", "evaluation", "state_model",
                "control", "expressible", "lowering_notes"}
    _missing(required, obj, "paradigm", problems)
    if stem is not None and obj.get("id") != stem:
        problems.append(f"paradigm: id {obj.get('id')!r} does not match file stem {stem!r}")
    control = obj.get("control")
    if isinstance(control, dict):
        _missing({"iteration", "conditional", "return", "assignment"}, control, "control", problems)
    if "expressible" in obj and not isinstance(obj["expressible"], list):
        problems.append("paradigm: 'expressible' must be a list")
    if obj.get("id") == KERNEL_PARADIGM:
        profile = obj.get("kernel_profile")
        if not isinstance(profile, dict):
            problems.append("paradigm: Kernel requires a kernel_profile object")
        else:
            _missing(KERNEL_PROFILE_KEYS, profile, "kernel_profile", problems)
            for key in sorted(set(profile) - KERNEL_PROFILE_KEYS):
                problems.append(f"kernel_profile: unknown key {key!r}")
            if profile.get("specification") != "ISO/IEC 9899":
                problems.append("kernel_profile: specification must be ISO/IEC 9899")
            _validate_kernel_interface(profile, "kernel_profile", "c_standards", problems)
    elif "kernel_profile" in obj:
        problems.append("paradigm: kernel_profile is reserved for Kernel")
    return problems


def load_target(targets_dir, target_id, schema=None):
    d = targets_dir or default_targets_dir()
    path = pathlib.Path(d) / f"{target_id}.t"
    obj = _load_json(path)
    problems = validate_target(obj, schema=schema, stem=target_id)
    if problems:
        raise TargetError(f"{path.name}: invalid target:\n  " + "\n  ".join(problems))
    return Target(obj, path)


def load_paradigm(targets_dir, paradigm_id):
    d = targets_dir or default_targets_dir()
    path = pathlib.Path(d) / "ti" / f"{paradigm_id}.ti"
    obj = _load_json(path)
    problems = validate_paradigm(obj, stem=paradigm_id)
    if problems:
        raise TargetError(f"{path.name}: invalid paradigm:\n  " + "\n  ".join(problems))
    return Paradigm(obj, path)


def validate_all(targets_dir=None, schema_path=None):
    """Validate every .t and .ti; check paradigm/hint cross-references."""
    d = pathlib.Path(targets_dir or default_targets_dir())
    schema = None
    sp = pathlib.Path(schema_path) if schema_path else default_schema_path(d)
    if sp.exists():
        try:
            schema = json.loads(sp.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError) as exc:
            return {"targets": [], "paradigms": [], "problems": [f"schema: {exc}"]}

    problems = []
    targets, paradigms = [], []
    paradigm_data = {}
    paradigm_ids = set(list_paradigms(d))
    for pid in list_paradigms(d):
        try:
            obj = _load_json(d / "ti" / f"{pid}.ti")
        except TargetError as exc:
            problems.append(f"ti/{pid}.ti: {exc}")
            continue
        problems.extend(f"ti/{pid}.ti: {p}" for p in validate_paradigm(obj, stem=pid))
        paradigms.append(pid)
        paradigm_data[pid] = obj
    for tid in list_targets(d):
        try:
            obj = _load_json(d / f"{tid}.t")
        except TargetError as exc:
            problems.append(f"{tid}.t: {exc}")
            continue
        problems.extend(f"{tid}.t: {p}" for p in validate_target(obj, schema=schema, stem=tid))
        if not isinstance(obj, dict):
            continue
        paradigm = obj.get("paradigm")
        if not isinstance(paradigm, str) or paradigm not in paradigm_ids:
            problems.append(f"{tid}.t: paradigm {paradigm!r} has no ti/*.ti file")
        hints = obj.get("hints", [])
        for hint in hints if isinstance(hints, list) else ():
            if not isinstance(hint, str) or hint not in paradigm_ids:
                problems.append(f"{tid}.t: hint {hint!r} has no ti/*.ti file")
        native = obj.get("native_pipeline")
        kernel = paradigm_data.get(KERNEL_PARADIGM, {})
        profile = kernel.get("kernel_profile") if isinstance(kernel, dict) else None
        if obj.get("kind") == "native-bridge" and isinstance(native, dict) and isinstance(profile, dict):
            for target_key, profile_key in (
                ("source_standard", "c_standards"),
                ("interface_format", "interface_format"),
                ("runtime_form", "runtime_form"),
            ):
                if native.get(target_key) != profile.get(profile_key):
                    problems.append(f"{tid}.t: native_pipeline.{target_key} must match "
                                    f"Kernel.ti kernel_profile.{profile_key}")
        targets.append(tid)
    return {"targets": sorted(targets), "paradigms": sorted(paradigms), "problems": problems}
