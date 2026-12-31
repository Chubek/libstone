"""ArchBE engine: validated architecture sessions and extensible generators.

ArchML is the sole source of architecture descriptions, codecs and state
semantics. Generators receive detached sessions; registry and output policy
are shared, not reimplemented by the individual generator families.
"""
from __future__ import annotations

from dataclasses import dataclass
from collections.abc import Iterable, Mapping
from types import ModuleType
import hashlib
import json
from pathlib import Path
from typing import Callable

from archml import api as ml

from .artifacts import _outputs, write_generated_directory
from archml.api import ArchMLError

SDK_VERSION = 1


def canonical(value):
    return json.dumps(value, sort_keys=True, ensure_ascii=True,
                      separators=(",", ":"), allow_nan=False)


def _json_copy(value, subject: str):
    try:
        encoded = json.dumps(value, sort_keys=True, separators=(",", ":"), allow_nan=False)
        return json.loads(encoded)
    except (TypeError, ValueError, RecursionError) as exc:
        raise ml.ArchMLError(f"{subject} must be JSON-compatible: {exc}") from exc


def architecture_context(
    ir: str,
    architectures: Iterable[dict],
    *,
    options: Mapping[str, object] | None = None,
) -> dict:
    """Create the plain, JSON-compatible context shared by all emitters.

    ArchDB inputs are validated at this boundary and copied, so an emitter
    cannot mutate a caller's database.  Generation options live under the
    ``options`` key and must have string keys and JSON-compatible values.  The
    default-on ``oracle`` option is materialized as a strict JSON boolean.
    """

    canonical_name = ir
    if isinstance(architectures, (str, bytes, Mapping)):
        raise ml.ArchMLError("architectures must be an iterable of ArchDB objects")
    validated = []
    try:
        iterator = iter(architectures)
    except TypeError as exc:
        raise ml.ArchMLError("architectures must be an iterable of ArchDB objects") from exc
    for index, archdb in enumerate(iterator):
        if not isinstance(archdb, dict):
            raise ml.ArchMLError(f"architectures[{index}] must be an ArchDB object")
        # Round-tripping through the public database boundary both validates
        # and creates a JSON-only deep copy with stable key handling.
        validated.append(ml.parse_database(ml.dump_database(archdb)))
    architecture_names = [archdb["architecture"] for archdb in validated]
    seen_names = set()
    for name in architecture_names:
        if name in seen_names:
            raise ml.ArchMLError(f"duplicate IR-generation architecture {name!r}")
        seen_names.add(name)

    if options is None:
        option_copy = {}
    else:
        if not isinstance(options, Mapping) or any(not isinstance(key, str) for key in options):
            raise ml.ArchMLError("generation options must be an object with string keys")
        option_copy = _json_copy(dict(options), "generation options")
    option_copy.setdefault("oracle", True)
    if type(option_copy["oracle"]) is not bool:
        raise ml.ArchMLError("generation option 'oracle' must be a boolean")
    pipeline_target = option_copy.get("target")
    if pipeline_target is not None:
        if not isinstance(pipeline_target, str) or not pipeline_target:
            raise ml.ArchMLError("generation option 'target' must be a nonempty string")
        if pipeline_target not in seen_names:
            raise ml.ArchMLError(
                f"generation option 'target' names unknown architecture "
                f"{pipeline_target!r}"
            )

    context = {
        "ir": canonical_name,
        "architectures": validated,
        "architecture_names": architecture_names,
        "options": option_copy,
    }
    # Keep this explicit invariant: stage and backend contexts may cross a
    # process boundary in future generators.
    _json_copy(context, "IR-generation context")
    return context


def _invoke(module: ModuleType, function_name: str, context: dict) -> dict[str, str]:
    """Invoke one plug-in with the canonical, JSON-only context contract."""

    producer = f"{module.__name__}.{function_name}"
    plugin_context = _json_copy(context, "IR-generation context")
    architectures = plugin_context["architectures"]
    target_name = plugin_context["options"].get("target")
    if architectures:
        if target_name is None:
            pipeline_database = min(
                architectures,
                key=lambda row: (
                    row["architecture"],
                    json.dumps(row, sort_keys=True, separators=(",", ":")),
                ),
            )
        else:
            pipeline_database = next(
                row for row in architectures
                if row["architecture"] == target_name
            )
    else:
        pipeline_database = None
    # Compatibility spellings stay at the invocation boundary; the public
    # context contract remains the four canonical keys.
    plugin_context.update({
        "databases": architectures,
        "archdbs": architectures,
        "selected_databases": architectures,
        "selected_archdbs": architectures,
        "targets": architectures,
        "database": pipeline_database,
        "db": pipeline_database,
        "archdb": pipeline_database,
        "pipeline_target": (
            pipeline_database["architecture"]
            if pipeline_database is not None else None
        ),
    })
    try:
        result = getattr(module, function_name)(plugin_context)
    except ArchMLError:
        raise
    except Exception as exc:
        raise ArchMLError(
            f"IR-generation plug-in {producer} failed: {type(exc).__name__}: {exc}"
        ) from exc
    return _outputs(result, producer)


@dataclass(frozen=True)
class Session:
    """Immutable serialized input; properties always return detached values."""
    representation: str
    _databases: tuple[str, ...]
    _options: str
    _dependencies: tuple[tuple[str, str], ...] = ()

    @property
    def architectures(self):
        return [ml.parse_database(raw) for raw in self._databases]

    @property
    def options(self):
        return json.loads(self._options)

    @property
    def dependencies(self):
        return dict(self._dependencies)

    @property
    def fingerprint(self):
        return hashlib.sha256(canonical([self.representation, self._databases,
                                         self._options, self._dependencies]).encode("ascii")).hexdigest()

    def context(self):
        return architecture_context(self.representation, self.architectures, options=self.options)


@dataclass(frozen=True)
class Generator:
    name: str
    description: str
    generate: Callable[[Session], dict[str, str]]


class Engine:
    """Public SDK for source loading, family registration and generation."""
    def __init__(self, *, standard=True):
        self._generators = {}
        if standard:
            from .generators import standard_generators
            for generator in standard_generators():
                self.register(generator)

    def register(self, generator: Generator):
        if not isinstance(generator, Generator) or not isinstance(generator.name, str) or not generator.name.isidentifier() or not callable(generator.generate):
            raise ml.ArchMLError("invalid ArchBE generator")
        name = generator.name.casefold()
        if name in self._generators:
            raise ml.ArchMLError(f"duplicate ArchBE generator {generator.name}")
        self._generators[name] = generator

    def generators(self):
        return tuple(self._generators[k] for k in sorted(self._generators))

    def session(self, sources=(), *, databases=(), representation="typed-tac",
                options=None, features=None, parameters=None):
        from .irgen.core import get_representation
        dependencies = {}
        dbs = list(databases)
        seen = set()
        for source in sources:
            path = Path(source).resolve(strict=True)
            if path in seen:
                raise ml.ArchMLError(f"duplicate ArchBE source {path}")
            seen.add(path)
            if path.suffix == ".arch":
                dbs.append(ml.compile_file(path, features=features, parameters=parameters,
                                           dependencies=dependencies))
            else:
                if features is not None or parameters is not None:
                    raise ml.ArchMLError("feature/parameter overrides require .arch sources")
                raw = path.read_bytes()
                dependencies[str(path)] = hashlib.sha256(raw).hexdigest()
                dbs.append(ml.parse_database(raw.decode("utf-8"), source=str(path)))
        if (features is not None or parameters is not None) and not seen:
            raise ml.ArchMLError("feature/parameter overrides require .arch sources")
        ctx = architecture_context(get_representation(representation).NAME, dbs, options=options)
        return Session(ctx["ir"], tuple(ml.dump_database(db) for db in ctx["architectures"]),
                       canonical(ctx["options"]), tuple(sorted(dependencies.items())))

    def standard_session(self, root=None, **kwargs):
        return self.session(ml.standard_spec_entry_points(root), **kwargs)

    def generate(self, name, session: Session):
        if not isinstance(session, Session):
            raise ml.ArchMLError("expected an ArchBE Session")
        if not isinstance(name, str) or name.casefold() not in self._generators:
            raise ml.ArchMLError(f"unknown ArchBE generator {name!r}")
        generator = self._generators[name.casefold()]
        try:
            files = generator.generate(session)
            return _outputs(files, generator.name)
        except ml.ArchMLError:
            raise
        except Exception as exc:
            raise ml.ArchMLError(f"{generator.name}: {exc}") from exc

    def write(self, name, session, destination, *, force=False, input_paths=()):
        # The actual input list includes transitive .arch imports.
        options = session.options
        protected = [*session.dependencies, *input_paths]
        for key in ("linker_script", "sandstone_bank", "sandstone_archml",
                    "assembler_program", "linker_program", "lto_driver"):
            value = options.get(key)
            if isinstance(value, str) and value and (key in ("linker_script", "sandstone_bank", "sandstone_archml") or "/" in value or "\\" in value):
                protected.append(value)
        for key in ("irsynth", "besynth"):
            spec = options.get(key)
            if isinstance(spec, dict) and isinstance(spec.get("engine"), str):
                protected.append(spec["engine"])
        return write_generated_directory(self.generate(name, session), destination,
                                         input_paths=protected, force=force)

    @staticmethod
    def stage(module, session):
        """Use the original pipeline invocation contract for family stages."""
        return _invoke(module, "emit", session.context())


ArchBE = Engine
