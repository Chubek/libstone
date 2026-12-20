#define PY_SSIZE_T_CLEAN
#define _XOPEN_SOURCE 700
#include <Python.h>
#include "typus_embed.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

struct typus_session {
    PyObject *session;
    PyObject *dispatcher;
};

static pthread_mutex_t init_mutex = PTHREAD_MUTEX_INITIALIZER;

unsigned typus_embed_version(void) { return TYPUS_EMBED_API_VERSION; }

void typus_result_dispose(typus_result *r) {
    if (!r) return;
    free(r->json);
    free(r->error);
    *r = (typus_result){0};
}

static typus_status set_error(typus_result *r, typus_status status, const char *message) {
    r->status = status;
    r->error = message ? strdup(message) : NULL;
    if (message && !r->error) r->status = TYPUS_OUT_OF_MEMORY;
    return r->status;
}

/* Requires the GIL. Consume the Python error and copy its printable value. */
static typus_status python_error(typus_result *r) {
    PyObject *type = NULL, *value = NULL, *trace = NULL, *text = NULL;
    typus_status status = TYPUS_ERROR;
    const char *message = "Typus Python operation failed";
    PyErr_Fetch(&type, &value, &trace);
    if (type && PyErr_GivenExceptionMatches(type, PyExc_MemoryError))
        status = TYPUS_OUT_OF_MEMORY;
    PyErr_NormalizeException(&type, &value, &trace);
    if (value) text = PyObject_Str(value);
    if (text) {
        const char *s = PyUnicode_AsUTF8(text);
        if (s) message = s;
    }
    status = set_error(r, status, message);
    Py_XDECREF(text);
    Py_XDECREF(type);
    Py_XDECREF(value);
    Py_XDECREF(trace);
    PyErr_Clear();
    return status;
}

static void ensure_python(void) {
    pthread_mutex_lock(&init_mutex);
    if (!Py_IsInitialized()) {
        Py_Initialize();
        /* Leave the runtime initialized for the process. Release the GIL so
         * subsequent calls (including from other threads) can acquire it. */
        PyEval_SaveThread();
    }
    pthread_mutex_unlock(&init_mutex);
}

static PyObject *import_sdk(const char *directory) {
    PyObject *path = PySys_GetObject("path"); /* borrowed until retained */
    PyObject *entry = NULL, *module = NULL, *file = NULL;
    char *expected = NULL, *actual = NULL, *joined = NULL;
    size_t n = strlen(directory);
    if (n > (size_t)-1 - sizeof("/typus_embed.py")) {
        PyErr_NoMemory();
        return NULL;
    }
    joined = malloc(n + sizeof("/typus_embed.py"));
    if (!joined) { PyErr_NoMemory(); return NULL; }
    snprintf(joined, n + sizeof("/typus_embed.py"), "%s/typus_embed.py", directory);
    expected = realpath(joined, NULL);
    free(joined);
    if (!expected) {
        PyErr_SetString(PyExc_ImportError, "SDK directory does not contain typus_embed.py");
        return NULL;
    }
    Py_XINCREF(path);
    entry = PyUnicode_DecodeFSDefault(directory);
    if (!entry || !path || !PyList_Check(path) || PyList_Insert(path, 0, entry) != 0) {
        if (!PyErr_Occurred()) PyErr_SetString(PyExc_ImportError, "invalid Python sys.path");
        goto done;
    }
    module = PyImport_ImportModule("typus_embed");
    /* Restore sys.path even if import failed, preserving its exception. */
    {
        PyObject *t = NULL, *v = NULL, *tb = NULL;
        PyErr_Fetch(&t, &v, &tb);
        Py_ssize_t i;
        for (i = 0; i < PyList_GET_SIZE(path); ++i)
            if (PyList_GET_ITEM(path, i) == entry) break;
        if (i < PyList_GET_SIZE(path) && PySequence_DelItem(path, i) != 0) {
            Py_XDECREF(t); Py_XDECREF(v); Py_XDECREF(tb);
            Py_CLEAR(module);
            goto done;
        }
        PyErr_Restore(t, v, tb);
    }
    if (!module) goto done;
    file = PyObject_GetAttrString(module, "__file__");
    if (file) {
        const char *spelling = PyUnicode_AsUTF8(file);
        if (spelling) actual = realpath(spelling, NULL);
    }
    if (!actual || strcmp(expected, actual) != 0) {
        PyErr_Clear();
        PyErr_SetString(PyExc_ImportError, "another Typus SDK is already imported; use the same SDK directory");
        Py_CLEAR(module);
    }
done:
    Py_XDECREF(path);
    Py_XDECREF(entry);
    Py_XDECREF(file);
    free(actual);
    free(expected);
    return module;
}

typus_status typus_session_create(const char *directory, size_t fuel,
                                  typus_session **out, typus_result *r) {
    if (!r) return TYPUS_INVALID_ARGUMENT;
    *r = (typus_result){0};
    if (out) *out = NULL;
    if (!directory || !*directory || !out)
        return set_error(r, TYPUS_INVALID_ARGUMENT, "SDK directory and output session are required");
    ensure_python();
    PyGILState_STATE gil = PyGILState_Ensure();
    PyObject *module = import_sdk(directory);
    PyObject *klass = NULL, *args = NULL, *kwargs = NULL, *session = NULL, *dispatch = NULL;
    typus_session *handle = NULL;
    if (!module) goto fail;
    klass = PyObject_GetAttrString(module, "Session");
    dispatch = PyObject_GetAttrString(module, "request_json");
    args = PyTuple_New(0);
    kwargs = Py_BuildValue("{s:K}", "fuel", (unsigned long long)(fuel ? fuel : 100000));
    if (!klass || !dispatch || !args || !kwargs) goto fail;
    if (!PyCallable_Check(klass) || !PyCallable_Check(dispatch)) {
        PyErr_SetString(PyExc_ImportError, "invalid Typus embedding SDK");
        goto fail;
    }
    session = PyObject_Call(klass, args, kwargs);
    if (!session) goto fail;
    handle = malloc(sizeof(*handle));
    if (!handle) { PyErr_NoMemory(); goto fail; }
    handle->session = session; session = NULL;
    handle->dispatcher = dispatch; dispatch = NULL;
    *out = handle;
    goto finish;
fail:
    python_error(r);
finish:
    Py_XDECREF(module); Py_XDECREF(klass); Py_XDECREF(args);
    Py_XDECREF(kwargs); Py_XDECREF(session); Py_XDECREF(dispatch);
    PyGILState_Release(gil);
    return r->status;
}

void typus_session_destroy(typus_session *s) {
    if (!s) return;
    PyGILState_STATE gil = PyGILState_Ensure();
    Py_DECREF(s->session);
    Py_DECREF(s->dispatcher);
    PyGILState_Release(gil);
    free(s);
}

static typus_status load(typus_session *s, const char *method, const char *value,
                         const char *filename, const char *base, typus_result *r) {
    if (!r) return TYPUS_INVALID_ARGUMENT;
    *r = (typus_result){0};
    if (!s || !value) return set_error(r, TYPUS_INVALID_ARGUMENT, "session and input are required");
    PyGILState_STATE gil = PyGILState_Ensure();
    PyObject *fn = PyObject_GetAttrString(s->session, method);
    PyObject *args = Py_BuildValue("(s)", value);
    PyObject *kw = PyDict_New();
    PyObject *f = filename ? PyUnicode_FromString(filename) : NULL;
    PyObject *b = base ? PyUnicode_FromString(base) : NULL;
    PyObject *reply = NULL;
    if (!fn || !args || !kw || (filename && !f) || (base && !b)) goto error;
    if (f && PyDict_SetItemString(kw, "filename", f) < 0) goto error;
    if (b && PyDict_SetItemString(kw, "base_dir", b) < 0) goto error;
    reply = PyObject_Call(fn, args, kw);
    if (!reply) goto error;
    goto done;
error:
    python_error(r);
done:
    Py_XDECREF(fn); Py_XDECREF(args); Py_XDECREF(kw);
    Py_XDECREF(f); Py_XDECREF(b); Py_XDECREF(reply);
    PyGILState_Release(gil);
    return r->status;
}

typus_status typus_load_source(typus_session *s, const char *source, const char *filename,
                               const char *base, typus_result *r) {
    return load(s, "load_source", source, filename, base, r);
}

typus_status typus_load_file(typus_session *s, const char *filename, typus_result *r) {
    return load(s, "load_file", filename, NULL, NULL, r);
}

typus_status typus_request(typus_session *s, const char *request, typus_result *r) {
    if (!r) return TYPUS_INVALID_ARGUMENT;
    *r = (typus_result){0};
    if (!s || !request) return set_error(r, TYPUS_INVALID_ARGUMENT, "session and request are required");
    PyGILState_STATE gil = PyGILState_Ensure();
    PyObject *input = PyUnicode_FromString(request);
    PyObject *reply = input ? PyObject_CallFunctionObjArgs(s->dispatcher, s->session, input, NULL) : NULL;
    const char *json = reply ? PyUnicode_AsUTF8(reply) : NULL;
    if (!json) python_error(r);
    else if (!(r->json = strdup(json))) set_error(r, TYPUS_OUT_OF_MEMORY, "could not allocate result");
    Py_XDECREF(input);
    Py_XDECREF(reply);
    PyGILState_Release(gil);
    return r->status;
}

/* Serialize via Python's JSON library rather than interpolating foreign source
 * strings into JSON. This also handles Unicode and embedded quote characters. */
static typus_status query(typus_session *s, const char *op, const char *expr,
                          const char *expected, const char *context, typus_result *r) {
    if (!r) return TYPUS_INVALID_ARGUMENT;
    *r = (typus_result){0};
    if (!s || !expr) return set_error(r, TYPUS_INVALID_ARGUMENT, "session and expression are required");
    PyGILState_STATE gil = PyGILState_Ensure();
    PyObject *args = Py_BuildValue("{s:s}", "expression", expr);
    PyObject *e = expected ? PyUnicode_FromString(expected) : NULL;
    PyObject *ctx = context ? PyUnicode_FromString(context) : NULL;
    PyObject *message = NULL, *module = NULL, *wire = NULL, *reply = NULL;
    if (!args || (expected && !e) || (context && !ctx)) goto error;
    if (e && PyDict_SetItemString(args, "expected", e) != 0) goto error;
    if (ctx && PyDict_SetItemString(args, "context", ctx) != 0) goto error;
    message = Py_BuildValue("{s:i,s:s,s:O}", "version", 1, "op", op, "args", args);
    if (!message) goto error;
    module = PyImport_ImportModule("json");
    if (!module) goto error;
    wire = PyObject_CallMethod(module, "dumps", "O", message);
    if (!wire) goto error;
    reply = PyObject_CallFunctionObjArgs(s->dispatcher, s->session, wire, NULL);
    if (!reply) goto error;
    {
        const char *json = PyUnicode_AsUTF8(reply);
        if (!json) goto error;
        if (!(r->json = strdup(json))) set_error(r, TYPUS_OUT_OF_MEMORY, "could not allocate result");
    }
    goto done;
error:
    python_error(r);
done:
    Py_XDECREF(args); Py_XDECREF(e); Py_XDECREF(ctx); Py_XDECREF(message);
    Py_XDECREF(module); Py_XDECREF(wire); Py_XDECREF(reply);
    PyGILState_Release(gil);
    return r->status;
}

typus_status typus_infer_core(typus_session *s, const char *expr, typus_result *r) {
    return query(s, "infer", expr, NULL, NULL, r);
}

typus_status typus_verify_core(typus_session *s, const char *expr, const char *expected, typus_result *r) {
    if (!expected) {
        if (!r) return TYPUS_INVALID_ARGUMENT;
        *r = (typus_result){0};
        return set_error(r, TYPUS_INVALID_ARGUMENT, "expected type is required");
    }
    return query(s, "verify", expr, expected, NULL, r);
}

typus_status typus_infer_object(typus_session *s, const char *expr, const char *context, typus_result *r) {
    return query(s, "infer_object", expr, NULL, context, r);
}

typus_status typus_verify_object(typus_session *s, const char *expr, const char *expected,
                                  const char *context, typus_result *r) {
    if (!expected) {
        if (!r) return TYPUS_INVALID_ARGUMENT;
        *r = (typus_result){0};
        return set_error(r, TYPUS_INVALID_ARGUMENT, "expected type is required");
    }
    return query(s, "verify_object", expr, expected, context, r);
}
