"""Memory-owning ctypes SDK for ArchCompute ABI 1, no third-party packages."""
import ctypes as C
import ctypes.util
import os
import threading
from contextlib import contextmanager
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
_DAG_PENDING, _DAG_READY, _DAG_CANCELLED = 0, 1, 2
_provider_callbacks = {}


@_RELEASE
def _release_provider(token):
    _provider_callbacks.pop(token, None)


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
        if hasattr(L, "ac_engine_discover_vulkan"):
            bind("ac_engine_discover_vulkan", INT, PTR, C.POINTER(SIZE))
        if hasattr(L, "ac_engine_discover_cuda"):
            bind("ac_engine_discover_cuda", INT, PTR, C.POINTER(SIZE))
            bind("ac_cuda_available", INT)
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
        if hasattr(L, "ac_dag_available"):
            bind("ac_dag_available", INT)
            bind("ac_dag_loop_create", PTR, C.c_uint, SIZE)
            bind("ac_dag_loop_pump", INT, PTR, INT)
            bind("ac_dag_loop_free", INT, PTR)
            bind("ac_engine_submit_dag", PTR, PTR, PTR, PTR, PTR, C.POINTER(_Binding), SIZE, C.POINTER(_Options))
            bind("ac_dag_job_cancel", INT, PTR)
            bind("ac_dag_job_poll", INT, PTR)
            bind("ac_dag_job_take_result", INT, PTR, C.POINTER(PTR))
            bind("ac_dag_job_free", INT, PTR)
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

    def discover_vulkan(self):
        if not hasattr(self.lib, "ac_engine_discover_vulkan"):
            raise RuntimeError("Vulkan discovery requires a newer ArchCompute library")
        count = SIZE()
        self._ok(self.lib.ac_engine_discover_vulkan(self._alive(), C.byref(count)))
        return count.value

    def cuda_available(self):
        """Return whether the native library was built with CUDA support."""
        return hasattr(self.lib, "ac_cuda_available") and bool(self.lib.ac_cuda_available())

    def discover_cuda(self):
        """Register eligible NVIDIA devices; return the number registered."""
        if not hasattr(self.lib, "ac_engine_discover_cuda"):
            raise RuntimeError("CUDA discovery requires a newer ArchCompute library")
        count = SIZE()
        self._ok(self.lib.ac_engine_discover_cuda(self._alive(), C.byref(count)))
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
                    try:
                        try:
                            text = str(exc).encode(errors="replace")
                        except BaseException:
                            text = b"Python provider raised an exception"
                        msg = text[:cap-1] + b"\0"
                        C.memmove(error, msg, len(msg))
                    except BaseException:
                        pass  # The declared failure status survives error-reporting failures.
                return -1

        handle = self._alive()
        token = id(callback)
        provider = _Provider(C.sizeof(_Provider), 1, resource._c(), token, callback, _release_provider)
        # A submitted job can outlive the engine. Pin the thunk until native
        # code releases its last provider reference, even on a worker thread.
        _provider_callbacks[token] = callback
        status = self.lib.ac_engine_register(handle, C.byref(provider))
        if status != 0:
            _provider_callbacks.pop(token, None)
            raise self._error()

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

    @contextmanager
    def _prepared(self, source, options):
        raw = source.encode()
        p = self._ptr(self.lib.ac_program_parse(raw, len(raw)))
        try:
            o = options._c()
            pl = self._ptr(self.lib.ac_engine_plan(self._alive(), p, C.byref(o)))
            try:
                yield p, pl, o
            finally:
                self.lib.ac_plan_free(pl)
        finally:
            self.lib.ac_program_free(p)

    def plan(self, source, options=Options()):
        with self._prepared(source, options) as (_, pl, _):
            return self._plan(pl)

    @staticmethod
    def _bindings(bindings):
        entries = []
        for name, words in bindings.items():
            words = tuple(words)
            if len(words) > 1 << 24 or any(not isinstance(w, int) or not 0 <= w <= 0xffffffff for w in words):
                raise ValueError("invalid input words")
            arr = (WORD * len(words))(*words)
            entries.append(_Binding(name.encode(), arr, len(arr)))
        return (_Binding * len(entries))(*entries)

    def _read_result(self, result):
        L = self.lib
        outputs, samples = {}, []
        for i in range(L.ac_result_count(result)):
            n, typ = SIZE(), INT()
            name = self._ptr(L.ac_result_name(result, i)).decode()
            words = self._ptr(L.ac_result_words(result, i, C.byref(n), C.byref(typ)))
            outputs[name] = (typ.value, tuple(words[j] for j in range(n.value)))
        for i in range(L.ac_result_sample_count(result)):
            s = _Sample()
            self._ok(L.ac_result_sample(result, i, C.byref(s)))
            samples.append(dict(node=s.node, offset=s.offset, count=s.count,
                                resource=s.resource.decode(), elapsed_ns=s.elapsed_ns))
        return dict(outputs=outputs, samples=samples)

    def run(self, source, bindings, options=Options()):
        L = self.lib
        with self._prepared(source, options) as (p, pl, o):
            array = self._bindings(bindings)
            result = self._ptr(L.ac_engine_run(self._alive(), p, pl, array, len(array), C.byref(o)))
            try:
                decoded = self._read_result(result)
                decoded["plan"] = self._plan(pl)
                return decoded
            finally:
                L.ac_result_free(result)

    def dag_available(self):
        """Whether the native library was built with LibEvt DAG support."""
        query = getattr(self.lib, "ac_dag_available", None)
        return bool(query and query())

    def dag_loop(self, workers=0, max_pending=0):
        """Create a native DAG loop owned by the current thread."""
        return DagLoop(self, workers, max_pending)

    def submit_dag(self, loop, source, bindings, options=Options()):
        """Submit without pumping; the job and loop can outlive this engine."""
        loop_handle = loop._alive()
        if self.lib._handle != loop._engine.lib._handle:
            raise ValueError("DAG loop uses a different ArchCompute library")
        with self._prepared(source, options) as (p, pl, o):
            array = self._bindings(bindings)
            job = DagJob(self, self._plan(pl))
            job._handle = self._ptr(self.lib.ac_engine_submit_dag(
                self._alive(), loop_handle, p, pl, array, len(array), C.byref(o)))
            return job

    def save_profiles(self, directory):
        self._ok(self.lib.ac_engine_save_profiles(self._alive(), os.fsencode(directory)))

    def load_profiles(self, directory):
        self._ok(self.lib.ac_engine_load_profiles(self._alive(), os.fsencode(directory)))


class DagCancelledError(RuntimeError):
    """A DAG job completed with cooperative cancellation."""


class DagLoop:
    """Owner-thread context manager; pump outstanding work before closing."""
    def __init__(self, engine, workers=0, max_pending=0):
        if not engine.dag_available():
            raise RuntimeError("LibEvt DAG support is unavailable in this ArchCompute library")
        if not isinstance(workers, int) or not 0 <= workers <= 64:
            raise ValueError("DAG workers must be between 0 and 64")
        if not isinstance(max_pending, int) or not 0 <= max_pending <= 1_000_000:
            raise ValueError("DAG max_pending must be between 0 and 1000000")
        self._engine = engine
        self._owner = threading.current_thread()
        self._handle = engine._ptr(engine.lib.ac_dag_loop_create(workers, max_pending))

    def _check_owner(self):
        if threading.current_thread() is not self._owner:
            raise RuntimeError("DAG loop owner thread required")

    def _alive(self):
        self._check_owner()
        if not self._handle:
            raise RuntimeError("DAG loop has been closed")
        return self._handle

    def pump(self, *, block=False):
        """Pump LibEvt; block=True may wait for a loop iteration."""
        self._engine._ok(self._engine.lib.ac_dag_loop_pump(self._alive(), bool(block)))

    def close(self):
        self._check_owner()
        if self._handle:
            self._engine._ok(self._engine.lib.ac_dag_loop_free(self._handle))
            self._handle = None

    def __enter__(self):
        self._alive()
        return self

    def __exit__(self, *_):
        self.close()


class DagJob:
    """One-shot DAG result. Only cancel can be called from another thread."""
    def __init__(self, engine, plan):
        self._engine = engine
        self._plan = plan
        self._owner = threading.current_thread()
        self._lock = threading.Lock()
        self._handle = None

    def _check_owner(self):
        if threading.current_thread() is not self._owner:
            raise RuntimeError("DAG job owner thread required")

    def _alive(self):
        if not self._handle:
            raise RuntimeError("DAG job has been closed")
        return self._handle

    def cancel(self):
        """Request cancellation without interrupting running providers."""
        with self._lock:
            self._engine._ok(self._engine.lib.ac_dag_job_cancel(self._alive()))

    def done(self):
        """Test whether a result, failure or cancellation can be collected."""
        self._check_owner()
        status = self._engine.lib.ac_dag_job_poll(self._alive())
        if status < 0:
            raise self._engine._error()
        return status == _DAG_READY

    def result(self):
        """Collect once, without pumping or waiting."""
        self._check_owner()
        result = PTR()
        L = self._engine.lib
        status = L.ac_dag_job_take_result(self._alive(), C.byref(result))
        if status < 0:
            raise self._engine._error()
        if status == _DAG_PENDING:
            raise RuntimeError("DAG job result is not ready")
        if status == _DAG_CANCELLED:
            raise DagCancelledError("ArchCompute DAG job cancelled")
        try:
            decoded = self._engine._read_result(result)
            decoded["plan"] = self._plan
            return decoded
        finally:
            L.ac_result_free(result)

    def close(self):
        """Discard the handle; pending work still needs to drain on its loop."""
        self._check_owner()
        with self._lock:
            if self._handle:
                self._engine._ok(self._engine.lib.ac_dag_job_free(self._handle))
                self._handle = None

    def __enter__(self):
        self._check_owner()
        self._alive()
        return self

    def __exit__(self, *_):
        self.close()
