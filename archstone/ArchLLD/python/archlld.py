"""ArchLLD's versioned C ABI, with owned Python results and checked errors."""
import ctypes as C
import ctypes.util
import json
import os
from pathlib import Path
from dataclasses import dataclass

class Error(RuntimeError):
    """ArchLLD rejected the requested operation."""

class _Input(C.Structure):
    _fields_ = [("name", C.c_char_p), ("data", C.c_void_p), ("size", C.c_size_t)]

_TRANSFORM = C.CFUNCTYPE(C.c_int,C.c_void_p,C.POINTER(_Input),C.c_size_t,C.c_char_p,C.POINTER(C.POINTER(_Input)),C.POINTER(C.c_size_t))
_RESOLVER = C.CFUNCTYPE(C.c_int, C.c_void_p, C.c_char_p, C.c_char_p, C.POINTER(C.c_uint64))

class Options(C.Structure):
    _fields_ = [("abi_version", C.c_uint32), ("entry", C.c_char_p),
                ("base", C.c_uint64), ("collect", C.c_int),
                ("relocatable", C.c_int), ("proof_required", C.c_int)]

    def __init__(self, entry="_start", base=0x400000, collect=False,
                 relocatable=False, proof_required=True):
        if not 0 <= base < (1 << 64):
            raise ValueError("base out of range")
        super().__init__(1, entry.encode(), base, int(collect),
                         int(relocatable), int(proof_required))

@dataclass(frozen=True)
class Result:
    image: bytes
    report: object
    proofs: str
    dot: str
    gbin: bytes

def _inputs(files):
    # Input may be a path or a (logical name, bytes) pair.
    names, buffers = [], []
    for item in files:
        if isinstance(item, (str, os.PathLike)):
            name, content = os.fspath(item), Path(item).read_bytes()
        else:
            name, content = item
        names.append(os.fsencode(name))
        buffers.append(C.create_string_buffer(bytes(content)))
    return (_Input * len(names))(*(_Input(n, C.cast(b, C.c_void_p), C.sizeof(b)-1)
                                   for n, b in zip(names, buffers))), buffers

class Engine:
    """One context. Close on the creating thread; no implicit library execution."""
    def __init__(self, formats=None, library=None):
        path = library or os.environ.get("ARCHLLD_LIBRARY") or ctypes.util.find_library("archlld")
        if not path:
            raise Error("set ARCHLLD_LIBRARY to libarchlld")
        self.lib = C.CDLL(os.fspath(path))
        p, pp, s, n, u, i = C.c_void_p, C.POINTER(C.c_void_p), C.c_char_p, C.c_size_t, C.c_uint64, C.c_int
        inp, opt = C.POINTER(_Input), C.POINTER(Options)
        declarations = {
            "archlld_abi_version": (C.c_uint32, []),
            "archlld_open": (p, [s]), "archlld_close": (None, [p]),
            "archlld_error": (s, [p]), "archlld_result_free": (None, [p]),
            "archlld_result_bytes": (p, [p, C.POINTER(n)]),
            "archlld_result_gbin": (p, [p, C.POINTER(n)]),
            "archlld_result_report": (s, [p]), "archlld_result_proofs": (s, [p]),
            "archlld_result_dot": (s, [p]), "archlld_inspect": (i, [p, inp, s, pp]),
            "archlld_link": (i, [p, inp, n, opt, pp]),
            "archlld_policy_link": (i, [p, inp, n, opt, s, s, pp]),
            "archlld_transform_link": (i, [p, inp, n, opt, _TRANSFORM, p, pp]),
            "archlld_native_available": (i, []),
            "archlld_native_link": (i, [p, inp, n, i, s, C.POINTER(s), n, pp]),
            "archlld_virtual_load": (i, [p, inp, s, u, pp]),
            "archlld_verify": (i, [p, inp, s]),
            "archlld_session_open": (i, [p, s, pp]), "archlld_session_close": (None, [p]),
            "archlld_session_link": (i, [p, p, s, inp, n, opt, pp]),
            "archlld_session_fork": (i, [p, p, s, u]),
            "archlld_session_restore": (i, [p, p, s, u, u]),
            "archlld_session_history": (i, [p, p, s, pp]),
            "archlld_session_compare": (i, [p, p, u, u, pp]),
            "archlld_system_open": (i, [p, s, pp]),
            "archlld_system_symbol": (i, [p, p, s, pp]),
            "archlld_system_close": (None, [p]),
            "archlld_space_new": (p, []), "archlld_space_free": (None, [p]),
            "archlld_space_version": (u, [p]),
            "archlld_plan_free": (None, [p]), "archlld_lease_free": (None, [p]),
            "archlld_space_plan": (i, [p, p, inp, s, u, pp]),
            "archlld_space_prepare_pe": (i, [p, p, inp, s, u, _RESOLVER, p, pp]),
            "archlld_space_commit": (i, [p, p, p]),
            "archlld_space_commit_batch": (i, [p, p, C.POINTER(p), n]),
            "archlld_space_lease": (i, [p, p, s, pp]),
            "archlld_space_unload": (i, [p, p, s]),
            "archlld_lease_read": (i, [p, p, u, n, pp]),
        }
        for name, (ret, args) in declarations.items():
            f = getattr(self.lib, name)
            f.restype, f.argtypes = ret, args
        if self.lib.archlld_abi_version() != 1:
            raise Error("incompatible ArchLLD ABI")
        formats = formats or os.environ.get("ARCHBFO_FORMAT_PATH")
        if not formats:
            raise Error("set ARCHBFO_FORMAT_PATH")
        self.ctx = self.lib.archlld_open(os.fsencode(formats))
        if not self.ctx:
            raise Error("unable to open ArchBFO catalogue")

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def close(self):
        if self.ctx:
            self.lib.archlld_close(self.ctx)
            self.ctx = None

    def _checked(self, code):
        if code:
            raise Error(self.lib.archlld_error(self.ctx).decode("utf-8", "replace"))

    def _check(self):
        if not self.ctx:
            raise Error("engine is closed")

    def _result(self, operation, *args):
        self._check()
        r = C.c_void_p()
        self._checked(operation(self.ctx, *args, C.byref(r)))
        try:
            def data(fn):
                size = C.c_size_t()
                addr = fn(r, C.byref(size))
                return C.string_at(addr, size.value) if size.value else b""
            return Result(data(self.lib.archlld_result_bytes),
                          json.loads(self.lib.archlld_result_report(r)),
                          self.lib.archlld_result_proofs(r).decode(),
                          self.lib.archlld_result_dot(r).decode("utf-8", "replace"),
                          data(self.lib.archlld_result_gbin))
        finally:
            self.lib.archlld_result_free(r)

    def inspect(self, file, format=""):
        inputs, buffers = _inputs([file])
        return self._result(self.lib.archlld_inspect, inputs, format.encode())

    def link(self, files, options=None, script=None):
        inputs, buffers = _inputs(files)
        opts = options or Options()
        if script is not None:
            language, source = script
            return self._result(self.lib.archlld_policy_link, inputs, len(inputs),
                                C.byref(opts), language.encode(), source.encode())
        return self._result(self.lib.archlld_link, inputs, len(inputs), C.byref(opts))

    def transform_link(self, files, transform, options=None):
        """Callback ([(name,bytes)], report) -> replacement inputs, then validate/link."""
        inputs, buffers = _inputs(files)
        opts = options or Options()
        keepalive, errors = [], []
        @_TRANSFORM
        def callback(user, original, count, report, out, out_count):
            try:
                source = [(os.fsdecode(original[i].name), C.string_at(original[i].data, original[i].size)) for i in range(count)]
                array, backing = _inputs(transform(source, json.loads(report)))
                keepalive.append((array, backing))
                out[0] = C.cast(array, C.POINTER(_Input))
                out_count[0] = len(array)
                return 0
            except BaseException as e:
                errors.append(e)
                return -1
        try:
            return self._result(self.lib.archlld_transform_link, inputs, len(inputs), C.byref(opts), callback, None)
        except Error as e:
            if errors:
                raise Error("compiler transformation failed") from errors[0]
            raise

    def native_link(self, files, mode="shared", entry="_start", needed=()):
        """Explicit structurally-validated ObjChain backend (if installed)."""
        inputs, buffers = _inputs(files)
        kind = {"partial":0, "shared":1, "pie":2}[mode]
        names = [name.encode() for name in needed]
        array = (C.c_char_p * len(names))(*names)
        return self._result(self.lib.archlld_native_link, inputs, len(inputs), kind, entry.encode(), array, len(names))

    def virtual_load(self, file, format="", base=0):
        inputs, buffers = _inputs([file])
        if not 0 <= base < (1 << 64):
            raise ValueError("base out of range")
        return self._result(self.lib.archlld_virtual_load, inputs, format.encode(), base)

    def verify(self, file, proof):
        self._check()
        inputs, buffers = _inputs([file])
        self._checked(self.lib.archlld_verify(self.ctx, inputs, proof.encode()))

    def session(self, directory):
        return Session(self, directory)

    def address_space(self):
        return AddressSpace(self)

    def system_library(self, path):
        return SystemLibrary(self, path)

class Session:
    def __init__(self, engine, directory):
        self.engine = engine
        self.handle = C.c_void_p()
        engine._check()
        engine._checked(engine.lib.archlld_session_open(engine.ctx, os.fsencode(directory), C.byref(self.handle)))

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def close(self):
        if self.handle:
            self.engine.lib.archlld_session_close(self.handle)
            self.handle = C.c_void_p()

    def _check(self):
        self.engine._check()
        if not self.handle:
            raise Error("session closed")

    def link(self, name, files, options=None):
        self._check()
        inputs, buffers = _inputs(files)
        opts = options or Options()
        return self.engine._result(self.engine.lib.archlld_session_link, self.handle, name.encode(),
                                   inputs, len(inputs), C.byref(opts))

    def history(self, name):
        self._check()
        return self.engine._result(self.engine.lib.archlld_session_history, self.handle, name.encode()).report

    def compare(self, left, right):
        self._check()
        return self.engine._result(self.engine.lib.archlld_session_compare, self.handle, left, right).report

    def fork(self, name, revision):
        self._check()
        self.engine._checked(self.engine.lib.archlld_session_fork(self.engine.ctx, self.handle, name.encode(), revision))

    def restore(self, name, expected, revision):
        self._check()
        self.engine._checked(self.engine.lib.archlld_session_restore(self.engine.ctx, self.handle, name.encode(), expected, revision))

class SystemLibrary:
    """Explicit native-library lease. Returned addresses expire at close."""
    def __init__(self, engine, path):
        engine._check()
        self.engine = engine
        self.handle = C.c_void_p()
        engine._checked(engine.lib.archlld_system_open(engine.ctx, os.fsencode(Path(path).resolve()), C.byref(self.handle)))

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def close(self):
        if self.handle:
            self.engine.lib.archlld_system_close(self.handle)
            self.handle = C.c_void_p()

    def symbol(self, name):
        self.engine._check()
        if not self.handle:
            raise Error("library closed")
        addr = C.c_void_p()
        self.engine._checked(self.engine.lib.archlld_system_symbol(self.engine.ctx, self.handle, name.encode(), C.byref(addr)))
        return addr.value

class _Owned:
    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def close(self):
        if self.handle:
            self._free(self.handle)
            self.handle = None

    def _checked(self):
        self.engine._check()
        if not self.handle:
            raise Error("closed loading handle")

class Plan(_Owned):
    def __init__(self, engine, handle):
        self.engine, self.handle, self._free = engine, handle, engine.lib.archlld_plan_free

class Lease(_Owned):
    def __init__(self, engine, handle):
        self.engine, self.handle, self._free = engine, handle, engine.lib.archlld_lease_free

    def read(self, address, count):
        self._checked()
        if not 0 <= address < 1<<64 or not 0 <= count <= 64<<20:
            raise ValueError("read outside address/size budget")
        return self.engine._result(self.engine.lib.archlld_lease_read, self.handle, address, count).image

class AddressSpace(_Owned):
    def __init__(self, engine):
        engine._check()
        self.engine, self._free = engine, engine.lib.archlld_space_free
        self.handle = engine.lib.archlld_space_new()
        if not self.handle:
            raise Error("cannot create address space")

    @property
    def version(self):
        self._checked()
        return self.engine.lib.archlld_space_version(self.handle)

    def plan(self, file, format="", base=0):
        self._checked()
        if not 0 <= base < 1<<64:
            raise ValueError("address outside range")
        inputs, buffers = _inputs([file])
        out = C.c_void_p()
        self.engine._checked(self.engine.lib.archlld_space_plan(self.engine.ctx, self.handle,
                             inputs, format.encode(), base, C.byref(out)))
        return Plan(self.engine, out)

    def prepare_pe(self, file, base, resolver, format=""):
        """Prepare guest PE fixups and IAT via resolver(module, name) -> address or None."""
        self._checked()
        if not 0 <= base < 1<<64:
            raise ValueError("address outside range")
        inputs, buffers = _inputs([file])
        out = C.c_void_p()
        errors = []
        @_RESOLVER
        def callback(user, module, symbol, address):
            try:
                value = resolver(module.decode("utf-8", "surrogateescape"),
                                 symbol.decode("utf-8", "surrogateescape"))
                if value is None or not 0 < value < 1<<64:
                    return -1
                address[0] = value
                return 0
            except BaseException as e:
                errors.append(e)
                return -1
        status = self.engine.lib.archlld_space_prepare_pe(self.engine.ctx, self.handle, inputs,
                    format.encode(), base, callback, None, C.byref(out))
        if errors:
            raise Error("guest resolver failed") from errors[0]
        self.engine._checked(status)
        return Plan(self.engine, out)

    def commit(self, plan):
        self._checked(); plan._checked()
        self.engine._checked(self.engine.lib.archlld_space_commit(self.engine.ctx, self.handle, plan.handle))

    def commit_batch(self, plans):
        self._checked()
        for plan in plans:
            plan._checked()
        arr = (C.c_void_p * len(plans))(*(p.handle for p in plans))
        self.engine._checked(self.engine.lib.archlld_space_commit_batch(self.engine.ctx, self.handle, arr, len(arr)))

    def lease(self, name):
        self._checked()
        out = C.c_void_p()
        self.engine._checked(self.engine.lib.archlld_space_lease(self.engine.ctx, self.handle, name.encode(), C.byref(out)))
        return Lease(self.engine, out)

    def unload(self, name):
        self._checked()
        self.engine._checked(self.engine.lib.archlld_space_unload(self.engine.ctx, self.handle, name.encode()))
