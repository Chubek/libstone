"""Trusted Extens1bl script policy adapter, no interpreter-specific glue.

Scripts may only propose a positive integer cost. They do not authorize a
semantic rewrite or modify the verifier, allocator, generated artifact, or DB.
The host supplies the exact shared library and script source explicitly.
"""
from __future__ import annotations

import ctypes as C
import json
from pathlib import Path
from threading import RLock

from archml.diagnostics import ArchMLError


class _String(C.Structure):
    _fields_ = [("data", C.c_void_p), ("size", C.c_size_t)]


class _ValueUnion(C.Union):
    _fields_ = [("boolean", C.c_int), ("i64", C.c_int64),
                ("f64", C.c_double), ("string", _String)]


class _Value(C.Structure):
    _fields_ = [("type", C.c_int), ("as_", _ValueUnion)]


class _Tree(C.Structure):
    pass


_Tree._fields_ = [("value", _Value), ("items", C.POINTER(_Tree)),
                 ("keys", C.POINTER(_String)), ("count", C.c_size_t)]
_Callback = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p, C.POINTER(_Value), C.c_size_t)


class _Function(C.Structure):
    _fields_ = [("name", C.c_char_p), ("params", C.POINTER(C.c_int)),
                ("argc", C.c_size_t), ("result", C.c_int),
                ("callback", _Callback), ("user", C.c_void_p)]


class ExtensionPolicy:
    """Cost hook for CCAMR (Lua), Lazuli (Ruby), or Xtl (Tcl)."""
    LANGUAGES = {"ccamr": 1, "lazuli": 2, "xtl": 3}

    def __init__(self, library: str | Path, language: str, source: str):
        if language not in self.LANGUAGES or not isinstance(source, str):
            raise ArchMLError("invalid ArchBE extension language/source")
        self.source = source.encode("utf-8")
        if len(self.source) > 65536 or b"\0" in self.source:
            raise ArchMLError("extension script size or NUL violation")
        self.language = language
        # No implicit dynamic loading or PATH search.
        path = Path(library).resolve(strict=True)
        self.lib = C.CDLL(str(path))
        self.lock = RLock()
        self._bind()
        if self.lib.ex1_abi_version() != 1 or self.lib.ex1_tree_api_version() != 1:
            raise ArchMLError("unsupported Extens1bl ABI")
        if not self.lib.ex1_available(self.LANGUAGES[language]):
            raise ArchMLError(f"Extens1bl backend unavailable: {language}")

    def _bind(self):
        for name, result, args in (
            ("ex1_abi_version", C.c_uint, []), ("ex1_tree_api_version", C.c_uint, []),
            ("ex1_available", C.c_int, [C.c_int]),
            ("ex1_registry_new", C.c_void_p, []),
            ("ex1_registry_free", None, [C.c_void_p]),
            ("ex1_register", C.c_int, [C.c_void_p, C.POINTER(_Function)]),
            ("ex1_open", C.c_int, [C.c_void_p, C.c_int, C.POINTER(C.c_void_p)]),
            ("ex1_close", None, [C.c_void_p]),
            ("ex1_return", C.c_int, [C.c_void_p, C.POINTER(_Value)]),
            ("ex1_fail", None, [C.c_void_p, C.c_char_p]),
            ("ex1_eval_tree", C.c_int, [C.c_void_p, C.c_char_p, C.c_size_t, C.c_char_p,
                                       C.POINTER(C.POINTER(_Tree))]),
            ("ex1_error", C.c_char_p, [C.c_void_p]),
        ):
            f = getattr(self.lib, name)
            f.restype, f.argtypes = result, args

    def _evaluate(self,fields, result_type):
        with self.lock:
            registry = self.lib.ex1_registry_new()
            if not registry:
                raise ArchMLError("Extens1bl registry allocation failed")
            session = C.c_void_p()
            keep = []
            try:
                for key, value in fields.items():
                    data = value.encode("utf-8") if isinstance(value, str) else value
                    tag = 4 if isinstance(data, bytes) else 2
                    def register(field, item, kind):
                        @_Callback
                        def callback(call, _user, _args, argc):
                            try:
                                if argc:
                                    raise ValueError("ArchBE query takes no arguments")
                                out = _Value()
                                out.type = kind
                                if kind == 4:
                                    out.as_.string = _String(C.cast(C.c_char_p(item),C.c_void_p), len(item))
                                else:
                                    out.as_.i64 = item
                                if self.lib.ex1_return(call, C.byref(out)) != 0:
                                    self.lib.ex1_fail(call, b"ArchBE result transport failed")
                            except BaseException:
                                self.lib.ex1_fail(call, b"ArchBE query failed")
                        desc = _Function(("archbe." + field).encode(), None, 0, kind, callback, None)
                        keep.append((desc, callback, item))
                        if self.lib.ex1_register(registry, C.byref(desc)):
                            raise ArchMLError("Extens1bl registry registration failed")
                    register(key, data, tag)
                if self.lib.ex1_open(registry, self.LANGUAGES[self.language], C.byref(session)):
                    raise ArchMLError("Extens1bl session open failed")
                result = C.POINTER(_Tree)()
                status = self.lib.ex1_eval_tree(session, self.source, len(self.source), result_type, C.byref(result))
                expected=2 if result_type==b"i64" else 4
                if status or not result or result.contents.value.type != expected:
                    error = self.lib.ex1_error(session) or b"invalid cost return"
                    raise ArchMLError(error.decode("utf-8", "replace"))
                if expected==2:return result.contents.value.as_.i64
                string=result.contents.value.as_.string
                if string.size>65536:raise ArchMLError("extension result size limit")
                return C.string_at(string.data,string.size).decode("utf-8")
            finally:
                if session.value:
                    self.lib.ex1_close(session)
                self.lib.ex1_registry_free(registry)

    def __call__(self, instruction: dict, weight: int, count: int, cycles: int) -> int:
        cost=self._evaluate({"weight":weight,"count":count,"cycles":cycles,
                             "operation":instruction["operation"],"instruction":instruction["id"]},b"i64")
        if not 1<=cost<=1000000:raise ArchMLError("extension cost outside [1,1000000]")
        return cost

    def propose_rules(self,target: str,width: int,goal: list):
        """Return untrusted JSON rewrite proposals to pass to IRSynth rules.
        The source must return a string containing a JSON list of rules.
        """
        raw=self._evaluate({"target":target,"width":width,
                            "goal":json.dumps(goal,separators=(",",":"))},b"string")
        try:rules=json.loads(raw)
        except (ValueError,TypeError) as exc:raise ArchMLError(f"invalid proposed rewrite JSON: {exc}") from exc
        if not isinstance(rules,list) or len(rules)>32:raise ArchMLError("invalid proposed rewrite list")
        return rules
