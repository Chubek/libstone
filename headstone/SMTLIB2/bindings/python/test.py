#!/usr/bin/env python3
"""Standalone test for the hand-written ctypes Python binding.

The test compiles the SMTLIB2 C ABI (``smtlib2_c.cpp``) into a local shared
library and then exercises create / execute / responses / error / exit, plus
null-argument and error-return robustness. It uses only the Python standard
library (ctypes, subprocess, os, sys, tempfile) -- no pip dependencies.

Two ways to supply the compiled C ABI:

  * Set ``SMTLIB2_C_LIB`` to the path of a prebuilt shared object (this is what
    the documented validation commands do); the test uses it directly, or
  * leave it unset and the test compiles ``../../include/smtlib2/smtlib2_c.cpp``
    into a local ``libsmtlib2_c*.so`` itself with ``c++ -std=c++17 -shared
    -fPIC``.

Run:
    SMTLIB2_C_LIB=/path/to/libsmtlib2_c.so python3 test.py
or simply:
    python3 test.py
"""

import ctypes
import os
import subprocess
import sys
import tempfile

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, _HERE)


def _compile_local():
    """Build the C ABI shared object from the in-tree single translation unit."""
    include = os.path.normpath(os.path.join(_HERE, "..", "..", "include"))
    src = os.path.join(include, "smtlib2", "smtlib2_c.cpp")
    if not os.path.isfile(src):
        raise SystemExit("cannot find C ABI source: %s" % src)

    # Prefer the harness-approved writable temp dir when available.
    approved = "/mnt/warble/tempdir/opencode"
    outdir = approved if os.path.isdir(approved) else tempfile.gettempdir()
    out = os.path.join(outdir, "libsmtlib2_c_pytest.so")

    cxx = os.environ.get("CXX") or "c++"
    cmd = [
        cxx, "-std=c++17", "-shared", "-fPIC",
        "-I", include, src, "-o", out,
    ]
    print("compiling C ABI:", " ".join(cmd))
    subprocess.run(cmd, check=True)
    return out


def _ensure_library():
    """Return a path to a usable C ABI shared object."""
    env = os.environ.get("SMTLIB2_C_LIB")
    if env:
        print("using SMTLIB2_C_LIB=%s" % env)
        return env
    return _compile_local()


# Resolve/compile the library and make it visible to the wrapper's default
# Library before it is ever constructed (loading is lazy, on first call).
_LIB_PATH = _ensure_library()
os.environ["SMTLIB2_C_LIB"] = _LIB_PATH

import smtlib2  # noqa: E402  (after the env var is set)


def main():
    smt = smtlib2

    # ---- version + create ----
    assert smt.version() == "0.1.0", smt.version()

    # High-level, ownership-safe sessions (context manager destroys them).
    with smt.Session() as a, smt.Session() as b:
        assert a.last_error() is None
        assert b.last_error() is None
        assert not a.exited()
        assert not b.exited()

        # ---- execute / responses ----
        assert a.execute("(assert false)(check-sat)") == smt.SMTLIB2_STATUS_OK
        assert a.responses() == "unsat\n", repr(a.responses())
        assert b.execute("(check-sat)") == smt.SMTLIB2_STATUS_OK
        assert b.responses() == "sat\n", repr(b.responses())

        # ---- error path: partial replies survive, borrowed string is copied ----
        earlier = b.responses()
        assert b.execute("(check-sat)(assert missing)") == smt.SMTLIB2_STATUS_ERROR
        assert b.responses() == "sat\n", repr(b.responses())
        assert "missing" in (b.last_error() or ""), repr(b.last_error())
        # ctypes copied the borrowed C string into an owned Python str, so the
        # earlier value is still intact after another execute invalidated it.
        assert earlier == "sat\n"

        # ---- error is cleared on a later success ----
        assert b.execute("(check-sat)") == smt.SMTLIB2_STATUS_OK
        assert b.last_error() is None

        # ---- null-argument robustness (no crash, no segfault) ----
        # A NULL script is handled by the C ABI and yields status 1.
        assert b.execute(None) == smt.SMTLIB2_STATUS_ERROR
        # An embedded NUL is rejected by the wrapper before reaching C.
        try:
            a.execute("(check-sat)\x00(exit)")
        except ValueError:
            pass
        else:
            raise AssertionError("expected embedded NUL to be rejected")
        # ctypes argtypes reject a wrong Python type rather than passing garbage.
        try:
            smt.execute("not-a-pointer", "(check-sat)")
        except (ctypes.ArgumentError, TypeError):
            pass
        else:
            raise AssertionError("expected ctypes to reject a non-pointer session")

        # ---- exit ----
        assert b.exited() is False
        assert b.execute("(exit)") == smt.SMTLIB2_STATUS_OK
        assert b.exited() is True
        # Commands after (exit) are errors, not sat/unsat answers.
        assert b.execute("(check-sat)") == smt.SMTLIB2_STATUS_ERROR

    # ---- use-after-destroy is an explicit wrapper error ----
    try:
        a.responses()
    except smt.SMTLIB2Error:
        pass
    else:
        raise AssertionError("expected SMTLIB2Error after destroy")

    # ---- low-level free functions mirror the C ABI, null session is safe ----
    p = smt.session_create()
    assert p, "session_create returned NULL"
    assert smt.exited(p) == 0
    assert smt.responses(None) == ""            # NULL session -> empty string
    assert smt.last_error(None) is None          # NULL session -> NULL error
    assert smt.execute(None, "(check-sat)") == smt.SMTLIB2_STATUS_ERROR
    assert smt.execute(p, "(set-logic QF_UF)(check-sat)") == smt.SMTLIB2_STATUS_OK
    assert smt.responses(p) == "sat\n", repr(smt.responses(p))
    assert smt.last_error(p) is None
    smt.session_destroy(p)

    print("hand-written ctypes Python binding: ok")


if __name__ == "__main__":
    main()
