"""Registry, context validation, and atomic output for IR generators."""

from __future__ import annotations

from collections.abc import Iterable, Mapping, Sequence
import importlib
import os
from pathlib import Path
import pkgutil
from types import ModuleType

from archml.api import compile_file
from archml.api import ArchMLError
from archml.api import standard_spec_entry_points
from ..core import architecture_context, _json_copy, _invoke
from ..artifacts import (_outputs, _safe_output_name, _check_destination, _tree_digest,
                         write_generated_directory, write_directory)


EXPECTED_REPRESENTATIONS = (
    "gated",
    "memory-ssa",
    "sea-of-nodes",
    "anf",
    "cps",
    "typed-tac",
    "untyped-tac",
    "supercombinators",
)

_EXPECTED_MODULES = (
    "gated",
    "memory_ssa",
    "sea_of_nodes",
    "anf",
    "cps",
    "typed_tac",
    "untyped_tac",
    "supercombinators",
)
_RESERVED_MODULES = {"core"}
_LAST_IMPORT_ERRORS: dict[str, Exception] = {}


def _normalise_name(name: str) -> str:
    if not isinstance(name, str) or not name.strip():
        raise ArchMLError("IR representation name must be a nonempty string")
    return name.strip().lower().replace("_", "-")


def _package_modules() -> list[ModuleType]:
    """Import current package modules in a stable order.

    Discovery deliberately happens on every registry query.  This lets a
    checkout acquire optional peer backends after :mod:`archml.irgen` itself
    has already been imported, and avoids making one missing backend break all
    of the others.
    """

    importlib.invalidate_caches()
    package = importlib.import_module(__package__)
    names = {
        info.name
        for info in pkgutil.walk_packages(package.__path__, package.__name__ + ".")
        if info.name.rsplit(".", 1)[-1] not in _RESERVED_MODULES
    }
    names.update(f"{package.__name__}.{name}" for name in _EXPECTED_MODULES)
    modules = []
    _LAST_IMPORT_ERRORS.clear()
    for qualified in sorted(names):
        try:
            modules.append(importlib.import_module(qualified))
        except ModuleNotFoundError as exc:
            # Missing optional backend modules are expected while a reduced
            # installation is being assembled.  A missing dependency *inside*
            # an existing module is a real error and must not be hidden.
            if exc.name != qualified:
                _LAST_IMPORT_ERRORS[qualified] = exc
        except Exception as exc:
            # One optional plug-in must not disable unrelated representations.
            # Discovery is repeated, so a module that is installed or repaired
            # later becomes available on the next query.
            _LAST_IMPORT_ERRORS[qualified] = exc
    return modules


def _representation_registry() -> tuple[dict[str, ModuleType], dict[str, set[str]]]:
    canonical: dict[str, ModuleType] = {}
    aliases: dict[str, set[str]] = {}
    for module in _package_modules():
        emitter = getattr(module, "emit_ir", None)
        if not callable(emitter):
            continue
        name = _normalise_name(getattr(module, "NAME", ""))
        if name in canonical and canonical[name] is not module:
            raise ArchMLError(f"duplicate IR representation name {name!r}")
        canonical[name] = module
        raw_aliases = getattr(module, "ALIASES", ())
        if isinstance(raw_aliases, str) or not isinstance(raw_aliases, Sequence):
            raise ArchMLError(f"IR representation {name!r} has invalid ALIASES")
        for raw_alias in (name, *raw_aliases):
            alias = _normalise_name(raw_alias)
            aliases.setdefault(alias, set()).add(name)
    return canonical, aliases


def available_representations() -> tuple[str, ...]:
    """Return canonical names of installed representation backends."""

    canonical, _ = _representation_registry()
    expected = [name for name in EXPECTED_REPRESENTATIONS if name in canonical]
    extra = sorted(set(canonical) - set(expected))
    return tuple(expected + extra)


def get_representation(name: str) -> ModuleType:
    """Resolve a canonical representation name or alias to its module."""

    canonical, aliases = _representation_registry()
    key = _normalise_name(name)
    matches = aliases.get(key)
    if not matches:
        expected_modules = dict(zip(EXPECTED_REPRESENTATIONS, _EXPECTED_MODULES))
        module_name = expected_modules.get(key)
        qualified = f"{__package__}.{module_name}" if module_name else None
        if qualified in _LAST_IMPORT_ERRORS:
            error = _LAST_IMPORT_ERRORS[qualified]
            raise ArchMLError(
                f"IR representation {name!r} could not be loaded: "
                f"{type(error).__name__}: {error}"
            ) from error
        installed = ", ".join(available_representations()) or "(none)"
        raise ArchMLError(
            f"unknown IR representation {name!r}; installed representations: {installed}"
        )
    if len(matches) != 1:
        choices = ", ".join(sorted(matches))
        raise ArchMLError(
            f"ambiguous IR representation alias {name!r}; use one of: {choices}"
        )
    return canonical[next(iter(matches))]


def pipeline_stages() -> tuple[ModuleType, ...]:
    """Return every installed pipeline stage in deterministic execution order."""

    stages = []
    for module in _package_modules():
        if callable(getattr(module, "emit_ir", None)):
            continue
        if getattr(module, "PIPELINE_STAGE", True) is False:
            continue
        if callable(getattr(module, "emit", None)):
            order = getattr(module, "STAGE_ORDER", getattr(module, "ORDER", 1000))
            if type(order) not in (int, float):
                raise ArchMLError(f"pipeline stage {module.__name__!r} has a nonnumeric order")
            stages.append((order, module.__name__, module))
    return tuple(module for _, _, module in sorted(stages, key=lambda row: row[:2]))


def build_context(ir, architectures, *, options=None):
    """IRGen compatibility wrapper around the ArchBE context boundary."""
    return architecture_context(_normalise_name(get_representation(ir).NAME),
                                architectures, options=options)


def generate_ir(
    ir: str,
    architectures: Iterable[dict],
    *,
    options: Mapping[str, object] | None = None,
    run_stages: bool = True,
) -> dict[str, str]:
    """Run one representation emitter and every installed pipeline stage."""

    context = build_context(ir, architectures, options=options)
    module = get_representation(context["ir"])
    generated = _invoke(module, "emit_ir", context)
    if "IR.c" not in generated or "IR.h" not in generated:
        raise ArchMLError(
            f"IR representation {context['ir']!r} must emit both IR.c and IR.h"
        )

    if run_stages and not getattr(module,"STANDALONE",False):
        for stage in pipeline_stages():
            additions = _invoke(stage, "emit", context)
            for name, text in additions.items():
                if name in generated and generated[name] != text:
                    raise ArchMLError(
                        f"pipeline stage {stage.__name__!r} conflicts on output {name!r}"
                    )
                generated[name] = text
    # IRSynth is opt-in. BESynth remains the compatible spelling and prefix.
    # Both use the same proof engine and the existing textual artifact contract.
    opts = context["options"]
    if "irsynth" in opts and "besynth" in opts:
        raise ArchMLError("choose either irsynth or besynth, not both")
    prefix = "IRSynth" if "irsynth" in opts else "BESynth"
    spec = opts.get("irsynth", opts.get("besynth"))
    if spec is not None:
        from archbe.irsynth import IRSynth
        if not isinstance(spec, dict) or set(spec) - {"engine", "inputs", "goal", "constants", "height", "rules", "profile", "registers", "operations", "literal_policy"}:
            raise ArchMLError("invalid BESynth generation options")
        if not {"engine", "inputs", "goal"} <= spec.keys():
            raise ArchMLError("BESynth requires engine, inputs and goal")
        target = context["options"].get("target")
        selected = [d for d in context["architectures"] if target is None or d["architecture"] == target]
        if len(selected) != 1:
            raise ArchMLError("select exactly one architecture for BESynth")
        sdk = IRSynth(spec["engine"])
        kwargs = {k:v for k,v in spec.items() if k != "engine"}
        bundle = sdk.synthesize(selected[0], **kwargs)
        sdk.verify(selected[0], bundle)
        for name, content in bundle.files.items():
            dest = prefix + "/" + (name + ".hex" if name == "Fragment.bin" else name)
            if dest in generated:
                raise ArchMLError("BESynth output collision")
            generated[dest] = content.hex() + "\n" if name == "Fragment.bin" else content.decode("utf-8")
        generated = _outputs(generated, "ArchBE " + prefix)
    return dict(sorted(generated.items()))


# A concise spelling for embedding callers.
generate = generate_ir


def compile_standard_architectures(
    root: str | os.PathLike[str] | None = None,
) -> list[dict]:
    """Compile all bundled stdspec entry points in stable path order."""

    return [compile_file(path) for path in standard_spec_entry_points(root)]
