"""Memory-owning ctypes SDK for ArchCompute ABI 1, no third-party packages."""
import ctypes as C
import ctypes.util
import os
from dataclasses import dataclass

U32 = 1
F32 = 2
ADD, SUB, MUL, AND, OR, XOR, MIN, MAX, SUM = range(1, 10)
WORD = C.c_uint32
WORDP = C.POINTER(WORD)
SIZE = C.c_size_t
PTR = C.c_void_p
STR = C.c_char_p
U64 = C.c_uint64
INT = C.c_int


class _Resource(C.Structure):
    _fields_ = [("struct_size", WORD), ("abi_version", WORD),
                ("id", STR), ("domain", STR), ("label", STR),
                ("kind", INT), ("access", INT),
                ("type_mask", U64), ("op_mask", U64), ("memory_bytes", U64),
                ("max_words", U64), ("latency_ns", C.c_double),
                ("ns_per_word", C.c_double), ("transfer_ns_per_word", C.c_double)]


class _Options(C.Structure):
    _fields_ = [("struct_size", WORD), ("abi_version", WORD),
                ("tile_words", SIZE), ("max_live_bytes", SIZE),
                ("parallel", INT), ("use_profiles", INT), ("integer_proofs", INT),
                ("synth_selection", INT), ("only_resource", STR), ("choose", PTR), ("choose_user", PTR)]


class _Binding(C.Structure):
    _fields_ = [("name", STR), ("words", WORDP), ("count", SIZE)]


class _Tile(C.Structure):
    _fields_ = [("node", SIZE), ("offset", SIZE), ("count", SIZE),
                ("resource", STR), ("estimated_ns", C.c_double)]


class _Sample(C.Structure):
    _fields_ = [("node", SIZE), ("offset", SIZE), ("count", SIZE),
                ("resource", STR), ("elapsed_ns", U64)]


_EXEC = C.CFUNCTYPE(INT, PTR, INT, INT, SIZE, WORDP, WORDP, WORDP, PTR, SIZE)
_RELEASE = C.CFUNCTYPE(None, PTR)


class _Provider(C.Structure):
    _fields_ = [("struct_size", WORD), ("abi_version", WORD),
                ("resource", _Resource), ("user", PTR), ("execute", _EXEC),
                ("release", _RELEASE)]


@dataclass(frozen=True)
class Resource:
    id: str
    domain: str
    label: str
    kind: int = 10
    access: int = 6
    type_mask: int = 1 << U32
    op_mask: int = sum(1 << op for op in range(1, 10))
    memory_bytes: int = 64 << 20
    max_words: int = 1 << 20
    latency_ns: float = 1000.0
    ns_per_word: float = 10.0
    transfer_ns_per_word: float = 0.0

    def _c(self):
        return _Resource(C.sizeof(_Resource), 1, self.id.encode(), self.domain.encode(),
                         self.label.encode(), self.kind, self.access, self.type_mask,
                         self.op_mask, self.memory_bytes, self.max_words, self.latency_ns,
                         self.ns_per_word, self.transfer_ns_per_word)


@dataclass(frozen=True)
class Options:
    tile_words: int = 65536
    max_live_bytes: int = 256 << 20
    parallel: bool = True
    use_profiles: bool = True
    integer_proofs: bool = False
    synth_selection: bool = False
    only_resource: str | None = None

    def _c(self):
        if not 0 < self.tile_words <= 1 << 24 or not 0 < self.max_live_bytes <= 1 << 30:
            raise ValueError("execution limits")
        return _Options(C.sizeof(_Options), 1, self.tile_words, self.max_live_bytes,
                        self.parallel, self.use_profiles, self.integer_proofs,
                        self.synth_selection, self.only_resource.encode() if self.only_resource else None, None, None)


class Engine:
    """Single control thread. Native providers can execute concurrently."""
    def __init__(self, library=None, cpu=True):
        self.lib = C.CDLL(library or os.environ.get("ARCHCOMPUTE_LIBRARY") or
                         ctypes.util.find_library("archcompute") or "libarchcompute.so")
        self._callbacks = []
        self._handle = None
        L = self.lib

        def bind(name, result, *args):
            f = getattr(L, name)
            f.restype, f.argtypes = result, list(args)

        bind("ac_abi_version", WORD)
        if L.ac_abi_version() != 1:
            raise RuntimeError("unsupported ArchCompute ABI")
        bind("ac_last_error", STR)
        bind("ac_engine_create", PTR)
        bind("ac_engine_free", None, PTR)
        bind("ac_engine_add_cpu", INT, PTR, INT)
        bind("ac_engine_add_parallel_cpu", INT, PTR, C.c_uint)
        bind("ac_engine_register", INT, PTR, C.POINTER(_Provider))
        bind("ac_engine_add_virtual", INT, PTR, C.POINTER(_Resource))
        bind("ac_engine_add_kernel_device", INT, PTR, C.POINTER(_Resource), STR)
        bind("ac_engine_add_ipc", INT, PTR, C.POINTER(_Resource), INT, INT, INT)
        bind("ac_engine_discover_opencl", INT, PTR, C.POINTER(SIZE))
        bind("ac_opencl_available", INT)
        bind("ac_ipc_available", INT)
        bind("ac_engine_resource_count", SIZE, PTR)
        bind("ac_engine_resource", INT, PTR, SIZE, C.POINTER(_Resource))
        bind("ac_program_parse", PTR, STR, SIZE)
        bind("ac_program_free", None, PTR)
        bind("ac_engine_plan", PTR, PTR, PTR, C.POINTER(_Options))
        bind("ac_plan_free", None, PTR)
        bind("ac_engine_verify_plan", INT, PTR, PTR, PTR, C.POINTER(_Options))
        bind("ac_plan_tile_count", SIZE, PTR)
        bind("ac_plan_tile", INT, PTR, SIZE, C.POINTER(_Tile))
        bind("ac_plan_tile_proof", STR, PTR, SIZE)
        bind("ac_plan_selection_proof", STR, PTR, SIZE)
        bind("ac_plan_score_count", SIZE, PTR, SIZE)
        bind("ac_plan_score", INT, PTR, SIZE, SIZE, C.POINTER(STR), C.POINTER(U64))
        bind("ac_engine_run", PTR, PTR, PTR, PTR, C.POINTER(_Binding), SIZE, C.POINTER(_Options))
        bind("ac_result_free", None, PTR)
        bind("ac_result_count", SIZE, PTR)
        bind("ac_result_name", STR, PTR, SIZE)
        bind("ac_result_words", WORDP, PTR, SIZE, C.POINTER(SIZE), C.POINTER(INT))
        bind("ac_result_sample_count", SIZE, PTR)
        bind("ac_result_sample", INT, PTR, SIZE, C.POINTER(_Sample))
        bind("ac_engine_save_profiles", INT, PTR, STR)
        bind("ac_engine_load_profiles", INT, PTR, STR)
        self._handle = self._ptr(L.ac_engine_create())
        try:
            if cpu:
                self._ok(L.ac_engine_add_cpu(self._handle, 0))
                self._ok(L.ac_engine_add_cpu(self._handle, 1))
        except BaseException:
            self.close()
            raise

    def _error(self):
        return RuntimeError(self.lib.ac_last_error().decode(errors="replace"))

    def _ok(self, status):
        if status != 0:
            raise self._error()

    def _ptr(self, value):
        if not value:
            raise self._error()
        return value

    def _alive(self):
        if not self._handle:
            raise RuntimeError("engine has been closed")
        return self._handle

    def close(self):
        if self._handle:
            self.lib.ac_engine_free(self._handle)
            self._handle = None
            self._callbacks.clear()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def resources(self):
        out = []
        h = self._alive()
        for i in range(self.lib.ac_engine_resource_count(h)):
            r = _Resource()
            self._ok(self.lib.ac_engine_resource(h, i, C.byref(r)))
            out.append(Resource(r.id.decode(), r.domain.decode(), r.label.decode(), r.kind,
                                r.access, r.type_mask, r.op_mask, r.memory_bytes,
                                r.max_words, r.latency_ns, r.ns_per_word, r.transfer_ns_per_word))
        return out

    def add_parallel_cpu(self, threads=0):
        self._ok(self.lib.ac_engine_add_parallel_cpu(self._alive(), threads))

    def discover_opencl(self):
        count = SIZE()
        self._ok(self.lib.ac_engine_discover_opencl(self._alive(), C.byref(count)))
        return count.value

    def add_virtual(self, resource):
        self._ok(self.lib.ac_engine_add_virtual(self._alive(), C.byref(resource._c())))

    def add_kernel_device(self, resource, path):
        self._ok(self.lib.ac_engine_add_kernel_device(self._alive(), C.byref(resource._c()), os.fsencode(path)))

    def add_ipc(self, resource, read_fd, write_fd, timeout_ms=30000):
        self._ok(self.lib.ac_engine_add_ipc(self._alive(), C.byref(resource._c()), read_fd, write_fd, timeout_ms))

    def register(self, resource, execute):
        """Trusted Python provider; execute(type, op, tuple(a), tuple(b)) -> words."""
        @_EXEC
        def callback(_user, typ, op, n, a, b, out, error, cap):
            try:
                result = tuple(execute(typ, op, tuple(a[i] for i in range(n)),
                                       tuple(b[i] for i in range(n)) if b else ()))
                if len(result) != (1 if op == SUM else n):
                    raise ValueError("provider output extent")
                for i, word in enumerate(result):
                    if not isinstance(word, int) or not 0 <= word <= 0xffffffff:
                        raise ValueError("provider output word")
                    out[i] = word
                return 0
            except BaseException as exc:
                if cap:
                    msg = str(exc).encode(errors="replace")[:cap-1] + b"\0"
                    C.memmove(error, msg, len(msg))
                return -1

        # No Python callback is invoked after native destruction; keep the
        # CFUNCTYPE and provider closure alive for the engine's full lifetime.
        provider = _Provider(C.sizeof(_Provider), 1, resource._c(), None, callback, _RELEASE())
        self._ok(self.lib.ac_engine_register(self._alive(), C.byref(provider)))
        self._callbacks.append(callback)

    def _plan(self, handle):
        out = []
        for i in range(self.lib.ac_plan_tile_count(handle)):
            t = _Tile()
            self._ok(self.lib.ac_plan_tile(handle, i, C.byref(t)))
            scores = {}
            for j in range(self.lib.ac_plan_score_count(handle, i)):
                name, score = STR(), U64()
                self._ok(self.lib.ac_plan_score(handle, i, j, C.byref(name), C.byref(score)))
                scores[name.value.decode()] = score.value
            out.append(dict(node=t.node, offset=t.offset, count=t.count, resource=t.resource.decode(),
                            estimated_ns=t.estimated_ns, proof=self.lib.ac_plan_tile_proof(handle, i).decode(),
                            selection_proof=self.lib.ac_plan_selection_proof(handle, i).decode(), scores=scores))
        return out

    def plan(self, source, options=Options()):
        raw = source.encode()
        p = self._ptr(self.lib.ac_program_parse(raw, len(raw)))
        try:
            o = options._c()
            pl = self._ptr(self.lib.ac_engine_plan(self._alive(), p, C.byref(o)))
            try:
                return self._plan(pl)
            finally:
                self.lib.ac_plan_free(pl)
        finally:
            self.lib.ac_program_free(p)

    def run(self, source, bindings, options=Options()):
        raw = source.encode()
        p = self._ptr(self.lib.ac_program_parse(raw, len(raw)))
        L = self.lib
        try:
            o = options._c()
            pl = self._ptr(L.ac_engine_plan(self._alive(), p, C.byref(o)))
            try:
                entries = []
                for name, words in bindings.items():
                    words = tuple(words)
                    if len(words) > 1 << 24 or any(not isinstance(w, int) or not 0 <= w <= 0xffffffff for w in words):
                        raise ValueError("invalid input words")
                    arr = (WORD * len(words))(*words)
                    entries.append(_Binding(name.encode(), arr, len(arr)))
                array = (_Binding * len(entries))(*entries)
                result = self._ptr(L.ac_engine_run(self._alive(), p, pl, array, len(array), C.byref(o)))
                try:
                    outputs, samples = {}, []
                    for i in range(L.ac_result_count(result)):
                        n, typ = SIZE(), INT()
                        name = L.ac_result_name(result, i).decode()
                        words = self._ptr(L.ac_result_words(result, i, C.byref(n), C.byref(typ)))
                        outputs[name] = (typ.value, tuple(words[j] for j in range(n.value)))
                    for i in range(L.ac_result_sample_count(result)):
                        s = _Sample()
                        self._ok(L.ac_result_sample(result, i, C.byref(s)))
                        samples.append(dict(node=s.node, offset=s.offset, count=s.count,
                                            resource=s.resource.decode(), elapsed_ns=s.elapsed_ns))
                    return dict(outputs=outputs, samples=samples, plan=self._plan(pl))
                finally:
                    L.ac_result_free(result)
            finally:
                L.ac_plan_free(pl)
        finally:
            L.ac_program_free(p)

    def save_profiles(self, directory):
        self._ok(self.lib.ac_engine_save_profiles(self._alive(), os.fsencode(directory)))

    def load_profiles(self, directory):
        self._ok(self.lib.ac_engine_load_profiles(self._alive(), os.fsencode(directory)))
