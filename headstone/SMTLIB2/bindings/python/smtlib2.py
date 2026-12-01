"""A hand-written ctypes wrapper for the Headstone SMTLIB2 C ABI.

This is NOT an XBind-generated binding. XBind (see ``SMTLIB2.xbind`` and
``AGENTS.md``) has a Python *inventory* but no Python *emitter*, so there is no
generated Python binding to ship. This module is a small, dependency-free
(standard-library ``ctypes`` only) wrapper written by hand around the existing,
unchanged C ABI declared in ``include/smtlib2/smtlib2_c.h`` and implemented by
the single translation unit ``include/smtlib2/smtlib2_c.cpp``.

The C ABI is a session-oriented API with exactly seven exports:

    smtlib2_session *  smtlib2_session_create (void);
    void               smtlib2_session_destroy(smtlib2_session *);
    int                smtlib2_exited        (const smtlib2_session *);
    const char *       smtlib2_version       (void);
    smtlib2_status     smtlib2_execute       (smtlib2_session *, const char *);
    const char *       smtlib2_responses     (const smtlib2_session *);
    const char *       smtlib2_last_error    (const smtlib2_session *);

(These are the real, documented exports. There is no db/target/assemble/encode
surface in this ABI; that is a different project's C API. This wrapper covers
the complete SMTLIB2 C ABI as it actually exists.)

Notes on semantics taken from smtlib2_c.h:
  * A session is caller-owned and must be released with destroy; ``Session``
    does this for you (context manager / close / __del__).
  * ``smtlib2_status`` is an int: 0 = success, 1 = error. Errors never
    masquerade as sat/unsat answers. On error, ``responses`` still holds the
    replies emitted before the failing command and ``last_error`` holds the
    diagnostic (or NULL when the last execute succeeded).
  * The strings from version/responses/last_error are *borrowed* on the C side.
    ctypes' ``c_char_p`` restype copies them into owned Python ``bytes`` on
    return, so the Python values stay valid across later executes/destroys.

Library discovery (first match wins):
  1. explicit ``path=`` passed to ``load()`` / ``Library(path)``;
  2. the ``SMTLIB2_C_LIB`` environment variable (absolute path or soname);
  3. ctypes' default loader search for common ``libsmtlib2_c.*`` names.
"""

from __future__ import annotations

import ctypes
import os

__all__ = [
    "SMTLIB2_STATUS_OK",
    "SMTLIB2_STATUS_ERROR",
    "SMTLIB2Error",
    "LibraryError",
    "Library",
    "Session",
    "load",
    "default_library",
    "session_create",
    "session_destroy",
    "exited",
    "version",
    "execute",
    "responses",
    "last_error",
]

# smtlib2_status is an int typedef: 0 success, 1 error.
SMTLIB2_STATUS_OK = 0
SMTLIB2_STATUS_ERROR = 1

_ENV_LIB = "SMTLIB2_C_LIB"

# Candidate sonames for ctypes' loader search when no explicit path is given.
# "libsmtlib2.so" matches the build command documented in README.md / the
# validation flow; the "_c" names match the test's self-compiled object.
_LIB_NAMES = (
    "libsmtlib2.so",
    "libsmtlib2_c.so",
    "libsmtlib2.dylib",
    "libsmtlib2_c.dylib",
    "libsmtlib2.dll",
    "libsmtlib2_c.dll",
    "smtlib2_c.dll",
)


class SMTLIB2Error(RuntimeError):
    """Wrapper-level misuse: NULL create, use after destroy, etc."""


class LibraryError(OSError):
    """The C ABI shared library could not be located or loaded."""


# Opaque stand-in for `struct smtlib2_session`; we only ever use pointers to it.
class smtlib2_session(ctypes.Structure):
    _fields_ = []


_SessionPtr = ctypes.POINTER(smtlib2_session)


def _load_cdll(path=None):
    """Return a configured ctypes.CDLL for the C ABI."""
    explicit = path or os.environ.get(_ENV_LIB)
    if explicit:
        try:
            return ctypes.CDLL(explicit)
        except OSError as exc:
            raise LibraryError(
                "cannot load SMTLIB2 C ABI from %r: %s" % (explicit, exc)
            ) from exc
    last = None
    for name in _LIB_NAMES:
        try:
            return ctypes.CDLL(name)
        except OSError as exc:
            last = exc
    raise LibraryError(
        "cannot find the SMTLIB2 C ABI shared library; set %s to its path "
        "or pass path= to load()" % _ENV_LIB
    ) from last


def _configure(lib):
    """Attach exact argtypes/restype from smtlib2_c.h to each symbol."""
    lib.smtlib2_session_create.argtypes = []
    lib.smtlib2_session_create.restype = _SessionPtr

    lib.smtlib2_session_destroy.argtypes = [_SessionPtr]
    lib.smtlib2_session_destroy.restype = None

    lib.smtlib2_exited.argtypes = [_SessionPtr]
    lib.smtlib2_exited.restype = ctypes.c_int

    lib.smtlib2_version.argtypes = []
    lib.smtlib2_version.restype = ctypes.c_char_p

    lib.smtlib2_execute.argtypes = [_SessionPtr, ctypes.c_char_p]
    lib.smtlib2_execute.restype = ctypes.c_int

    lib.smtlib2_responses.argtypes = [_SessionPtr]
    lib.smtlib2_responses.restype = ctypes.c_char_p

    lib.smtlib2_last_error.argtypes = [_SessionPtr]
    lib.smtlib2_last_error.restype = ctypes.c_char_p
    return lib


def _decode(raw):
    """c_char_p returns owned bytes (None for NULL); convert to str/None."""
    if raw is None:
        return None
    return raw.decode("utf-8", "replace")


def _as_cstring(value):
    """Coerce str/bytes/None to a C string; reject embedded NUL bytes.

    ctypes.c_char_p maps None -> NULL (the C ABI handles a NULL script by
    returning status 1). An embedded NUL would be silently truncated by C,
    so reject it rather than let a script be mis-executed.
    """
    if value is None:
        return None
    if isinstance(value, bytes):
        data = value
    elif isinstance(value, str):
        data = value.encode("utf-8")
    else:
        raise TypeError("script must be str, bytes, or None")
    if b"\x00" in data:
        raise ValueError("embedded NUL byte in script; C strings cannot hold NUL")
    return data


class Library:
    """One loaded, configured instance of the C ABI.

    The object owns the underlying ctypes.CDLL handle; keep it alive. Its
    methods mirror the seven C exports one-for-one and return raw results
    (int status, int exited flag, str/None strings). For ownership-safe use,
    prefer ``Library.new_session()`` / ``Session``.
    """

    def __init__(self, path=None):
        self._cdll = _configure(_load_cdll(path))
        self.path = path or os.environ.get(_ENV_LIB)

    # ---- raw C ABI ----
    def session_create(self):
        return self._cdll.smtlib2_session_create()

    def session_destroy(self, session):
        self._cdll.smtlib2_session_destroy(session)

    def exited(self, session):
        return self._cdll.smtlib2_exited(session)

    def version(self):
        return _decode(self._cdll.smtlib2_version())

    def execute(self, session, script):
        return self._cdll.smtlib2_execute(session, _as_cstring(script))

    def responses(self, session):
        return _decode(self._cdll.smtlib2_responses(session))

    def last_error(self, session):
        return _decode(self._cdll.smtlib2_last_error(session))

    # ---- convenience ----
    def new_session(self):
        return Session(self)


class Session:
    """Ownership-safe wrapper around one smtlib2_session handle."""

    def __init__(self, library=None):
        self._lib = library if library is not None else default_library()
        # Set a safe state up front so __del__/destroy() are harmless even if
        # session_create() fails and __init__ raises.
        self._ptr = None
        self._closed = True
        ptr = self._lib.session_create()
        if not ptr:
            raise SMTLIB2Error("smtlib2_session_create returned NULL")
        self._ptr = ptr
        self._closed = False

    @property
    def closed(self):
        return self._closed

    def _check(self):
        if self._closed or not self._ptr:
            raise SMTLIB2Error("session has already been destroyed")

    def destroy(self):
        """Release the session. Idempotent (safe to call more than once)."""
        if not self._closed:
            self._lib.session_destroy(self._ptr)
            self._ptr = None
            self._closed = True

    close = destroy

    def execute(self, script):
        """Run a script; return the raw int status (0 ok, 1 error)."""
        self._check()
        return self._lib.execute(self._ptr, script)

    def responses(self):
        """Return replies from the last execute as an owned Python str."""
        self._check()
        return self._lib.responses(self._ptr)

    def last_error(self):
        """Return the last diagnostic as str, or None when there is none."""
        self._check()
        return self._lib.last_error(self._ptr)

    def exited(self):
        """Return True once (exit) has been processed."""
        self._check()
        return bool(self._lib.exited(self._ptr))

    def __enter__(self):
        return self

    def __exit__(self, *exc_info):
        self.destroy()
        return False

    def __del__(self):
        try:
            self.destroy()
        except Exception:
            pass


# ---- module-level convenience (uses a lazily-created default Library) ----
_DEFAULT_LIBRARY = None


def load(path=None):
    """Load a specific C ABI shared object and return a configured Library."""
    return Library(path)


def default_library():
    """Return the process-wide default Library, creating it on first use."""
    global _DEFAULT_LIBRARY
    if _DEFAULT_LIBRARY is None:
        _DEFAULT_LIBRARY = Library()
    return _DEFAULT_LIBRARY


def session_create():
    return default_library().session_create()


def session_destroy(session):
    default_library().session_destroy(session)


def exited(session):
    return default_library().exited(session)


def version():
    return default_library().version()


def execute(session, script):
    return default_library().execute(session, script)


def responses(session):
    return default_library().responses(session)


def last_error(session):
    return default_library().last_error(session)
