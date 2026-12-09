#include "domsleigh.h"

#include <Python.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef DOMSLEIGH_PYTHON_PATH
#define DOMSLEIGH_PYTHON_PATH ""
#endif

#if defined(_MSC_VER)
__declspec(thread) static char domsleigh_error[4096];
#else
static _Thread_local char domsleigh_error[4096];
#endif

struct DomsleighHandle {
  PyObject *object;
  char *type_name;
  size_t refs;
};

static PyObject *domsleigh_module;
static int domsleigh_owned_python;
static int domsleigh_path_added;

static void set_error(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(domsleigh_error, sizeof(domsleigh_error), fmt, ap);
  va_end(ap);
}

static void clear_error(void) {
  domsleigh_error[0] = '\0';
}

static char *copy_c_string(const char *text) {
  size_t len;
  char *out;

  if (text == NULL) {
    return NULL;
  }
  len = strlen(text);
  out = (char *)malloc(len + 1);
  if (out == NULL) {
    set_error("out of memory");
    return NULL;
  }
  memcpy(out, text, len + 1);
  return out;
}

static char *py_string_to_c(PyObject *object) {
  PyObject *unicode = NULL;
  PyObject *bytes = NULL;
  const char *data;
  char *out;

  if (object == NULL) {
    return NULL;
  }
  if (PyUnicode_Check(object)) {
    unicode = object;
    Py_INCREF(unicode);
  } else if (PyBytes_Check(object)) {
    data = PyBytes_AsString(object);
    return data == NULL ? NULL : copy_c_string(data);
  } else {
    unicode = PyObject_Str(object);
  }
  if (unicode == NULL) {
    return NULL;
  }
  bytes = PyUnicode_AsUTF8String(unicode);
  Py_DECREF(unicode);
  if (bytes == NULL) {
    return NULL;
  }
  data = PyBytes_AsString(bytes);
  out = data == NULL ? NULL : copy_c_string(data);
  Py_DECREF(bytes);
  return out;
}

static void set_python_error(const char *context) {
  PyObject *type = NULL;
  PyObject *value = NULL;
  PyObject *traceback = NULL;
  char *message = NULL;

  if (!PyErr_Occurred()) {
    set_error("%s failed", context);
    return;
  }
  PyErr_Fetch(&type, &value, &traceback);
  PyErr_NormalizeException(&type, &value, &traceback);
  if (value != NULL) {
    message = py_string_to_c(value);
  } else if (type != NULL) {
    message = py_string_to_c(type);
  }
  set_error("%s: %s", context, message != NULL ? message : "python exception");
  free(message);
  Py_XDECREF(type);
  Py_XDECREF(value);
  Py_XDECREF(traceback);
}

static int add_sys_path(const char *path) {
  PyObject *sys_path;
  PyObject *py_path;
  int contains;

  if (path == NULL || path[0] == '\0') {
    return 1;
  }
  sys_path = PySys_GetObject("path");
  if (sys_path == NULL || !PyList_Check(sys_path)) {
    set_error("python sys.path is not available");
    return 0;
  }
  py_path = PyUnicode_FromString(path);
  if (py_path == NULL) {
    set_python_error("creating python path");
    return 0;
  }
  contains = PySequence_Contains(sys_path, py_path);
  if (contains < 0) {
    Py_DECREF(py_path);
    set_python_error("checking python path");
    return 0;
  }
  if (!contains && PyList_Insert(sys_path, 0, py_path) < 0) {
    Py_DECREF(py_path);
    set_python_error("adding python path");
    return 0;
  }
  Py_DECREF(py_path);
  return 1;
}

static int ensure_python(void) {
  PyGILState_STATE gil;
  const char *extra_path;

  if (!Py_IsInitialized()) {
    Py_Initialize();
    domsleigh_owned_python = 1;
  }
  if (!Py_IsInitialized()) {
    set_error("could not initialize Python");
    return 0;
  }

  gil = PyGILState_Ensure();
  if (!domsleigh_path_added) {
    extra_path = getenv("DOMSLEIGH_PYTHONPATH");
    if (!add_sys_path(extra_path) || !add_sys_path(DOMSLEIGH_PYTHON_PATH)) {
      PyGILState_Release(gil);
      return 0;
    }
    domsleigh_path_added = 1;
  }
  if (domsleigh_module == NULL) {
    domsleigh_module = PyImport_ImportModule("domsleigh");
    if (domsleigh_module == NULL) {
      set_python_error("import domsleigh");
      PyGILState_Release(gil);
      return 0;
    }
  }
  PyGILState_Release(gil);
  return 1;
}

static PyObject *module_function(const char *name) {
  PyObject *func;

  func = PyObject_GetAttrString(domsleigh_module, name);
  if (func == NULL) {
    set_python_error(name);
    return NULL;
  }
  if (!PyCallable_Check(func)) {
    Py_DECREF(func);
    set_error("domsleigh.%s is not callable", name);
    return NULL;
  }
  return func;
}

static PyObject *import_function(const char *module_name, const char *name) {
  PyObject *module;
  PyObject *func;

  module = PyImport_ImportModule(module_name);
  if (module == NULL) {
    set_python_error(module_name);
    return NULL;
  }
  func = PyObject_GetAttrString(module, name);
  Py_DECREF(module);
  if (func == NULL) {
    set_python_error(name);
    return NULL;
  }
  if (!PyCallable_Check(func)) {
    Py_DECREF(func);
    set_error("%s.%s is not callable", module_name, name);
    return NULL;
  }
  return func;
}

static PyObject *unicode_from_buffer(const char *source, size_t size) {
  if (source == NULL) {
    set_error("source is NULL");
    return NULL;
  }
  if (size == 0) {
    size = strlen(source);
  }
  return PyUnicode_DecodeUTF8(source, (Py_ssize_t)size, "strict");
}

static PyObject *none_or_string(const char *text) {
  if (text == NULL || text[0] == '\0') {
    Py_RETURN_NONE;
  }
  return PyUnicode_FromString(text);
}

static PyObject *csv_to_list(const char *csv) {
  PyObject *list;
  const char *start;
  const char *end;

  list = PyList_New(0);
  if (list == NULL) {
    return NULL;
  }
  if (csv == NULL || csv[0] == '\0') {
    return list;
  }

  start = csv;
  while (*start != '\0') {
    PyObject *item;
    while (*start == ' ' || *start == '\t' || *start == ',') {
      start++;
    }
    end = start;
    while (*end != '\0' && *end != ',') {
      end++;
    }
    while (end > start && (end[-1] == ' ' || end[-1] == '\t')) {
      end--;
    }
    if (end > start) {
      item = PyUnicode_FromStringAndSize(start, (Py_ssize_t)(end - start));
      if (item == NULL || PyList_Append(list, item) < 0) {
        Py_XDECREF(item);
        Py_DECREF(list);
        return NULL;
      }
      Py_DECREF(item);
    }
    start = *end == ',' ? end + 1 : end;
  }
  return list;
}

static DomsleighHandle *wrap_object(PyObject *object) {
  DomsleighHandle *handle;
  PyObject *type = NULL;
  PyObject *name = NULL;
  char *type_name = NULL;

  if (object == NULL) {
    return NULL;
  }
  handle = (DomsleighHandle *)calloc(1, sizeof(*handle));
  if (handle == NULL) {
    Py_DECREF(object);
    set_error("out of memory");
    return NULL;
  }
  type = PyObject_Type(object);
  if (type != NULL) {
    name = PyObject_GetAttrString(type, "__name__");
    if (name != NULL) {
      type_name = py_string_to_c(name);
    }
  }
  Py_XDECREF(name);
  Py_XDECREF(type);
  handle->object = object;
  handle->type_name = type_name != NULL ? type_name : copy_c_string("object");
  handle->refs = 1;
  return handle;
}

static DomsleighHandle *call_unary_text(const char *function_name,
                                        const char *source,
                                        size_t size) {
  PyGILState_STATE gil;
  PyObject *func = NULL;
  PyObject *text = NULL;
  PyObject *result = NULL;

  clear_error();
  if (!ensure_python()) {
    return NULL;
  }
  gil = PyGILState_Ensure();
  func = module_function(function_name);
  text = unicode_from_buffer(source, size);
  if (func != NULL && text != NULL) {
    result = PyObject_CallFunctionObjArgs(func, text, NULL);
    if (result == NULL) {
      set_python_error(function_name);
    }
  }
  Py_XDECREF(text);
  Py_XDECREF(func);
  PyGILState_Release(gil);
  return wrap_object(result);
}

int domsleigh_initialize(void) {
  clear_error();
  return ensure_python() ? DOMSLEIGH_OK : DOMSLEIGH_ERR_PYTHON;
}

void domsleigh_shutdown(void) {
  PyGILState_STATE gil;

  if (!Py_IsInitialized()) {
    return;
  }
  gil = PyGILState_Ensure();
  Py_XDECREF(domsleigh_module);
  domsleigh_module = NULL;
  PyGILState_Release(gil);

  if (domsleigh_owned_python) {
    Py_FinalizeEx();
    domsleigh_owned_python = 0;
    domsleigh_path_added = 0;
  }
}

const char *domsleigh_last_error(void) {
  return domsleigh_error[0] == '\0' ? NULL : domsleigh_error;
}

void domsleigh_clear_error(void) {
  clear_error();
}

DomsleighHandle *domsleigh_handle_retain(DomsleighHandle *handle) {
  if (handle != NULL) {
    handle->refs++;
  }
  return handle;
}

void domsleigh_handle_free(DomsleighHandle *handle) {
  PyGILState_STATE gil;

  if (handle == NULL) {
    return;
  }
  if (handle->refs > 1) {
    handle->refs--;
    return;
  }
  if (Py_IsInitialized() && handle->object != NULL) {
    gil = PyGILState_Ensure();
    Py_DECREF(handle->object);
    PyGILState_Release(gil);
  }
  free(handle->type_name);
  free(handle);
}

void domsleigh_free(DomsleighHandle *handle) {
  domsleigh_handle_free(handle);
}

const char *domsleigh_handle_type(const DomsleighHandle *handle) {
  return handle == NULL ? NULL : handle->type_name;
}

DomsleighHandle *domsleigh_parse(const char *source, size_t size, const char *kind) {
  PyGILState_STATE gil;
  PyObject *func = NULL;
  PyObject *text = NULL;
  PyObject *py_kind = NULL;
  PyObject *result = NULL;

  clear_error();
  if (!ensure_python()) {
    return NULL;
  }
  gil = PyGILState_Ensure();
  func = module_function("parse");
  text = unicode_from_buffer(source, size);
  py_kind = none_or_string(kind);
  if (func != NULL && text != NULL && py_kind != NULL) {
    result = PyObject_CallFunctionObjArgs(func, text, py_kind, NULL);
    if (result == NULL) {
      set_python_error("domsleigh.parse");
    }
  }
  Py_XDECREF(py_kind);
  Py_XDECREF(text);
  Py_XDECREF(func);
  PyGILState_Release(gil);
  return wrap_object(result);
}

DomsleighHandle *domsleigh_parse_file(const char *path, const char *kind) {
  if (path == NULL) {
    set_error("path is NULL");
    return NULL;
  }
  return domsleigh_parse(path, strlen(path), kind);
}

DomsleighHandle *domsleigh_parse_pspec(const char *source, size_t size) {
  return call_unary_text("parse_pspec", source, size);
}

DomsleighHandle *domsleigh_parse_cspec(const char *source, size_t size) {
  return call_unary_text("parse_cspec", source, size);
}

DomsleighHandle *domsleigh_parse_slaspec(const char *source, size_t size) {
  return call_unary_text("parse_slaspec", source, size);
}

DomsleighHandle *domsleigh_parse_pcode_ir(const char *source, size_t size) {
  PyGILState_STATE gil;
  PyObject *func = NULL;
  PyObject *text = NULL;
  PyObject *result = NULL;

  clear_error();
  if (!ensure_python()) {
    return NULL;
  }
  gil = PyGILState_Ensure();
  func = import_function("domsleigh.pcode_ir", "parse_ir");
  text = unicode_from_buffer(source, size);
  if (func != NULL && text != NULL) {
    result = PyObject_CallFunctionObjArgs(func, text, NULL);
    if (result == NULL) {
      set_python_error("domsleigh.pcode_ir.parse_ir");
    }
  }
  Py_XDECREF(text);
  Py_XDECREF(func);
  PyGILState_Release(gil);
  return wrap_object(result);
}

DomsleighHandle *domsleigh_load_architecture(const char *path, const char *name) {
  PyGILState_STATE gil;
  PyObject *func = NULL;
  PyObject *args = NULL;
  PyObject *kwargs = NULL;
  PyObject *result = NULL;

  clear_error();
  if (path == NULL) {
    set_error("path is NULL");
    return NULL;
  }
  if (!ensure_python()) {
    return NULL;
  }
  gil = PyGILState_Ensure();
  func = module_function("load_architecture");
  args = Py_BuildValue("(s)", path);
  kwargs = PyDict_New();
  if (kwargs != NULL && name != NULL && name[0] != '\0') {
    PyObject *py_name = PyUnicode_FromString(name);
    if (py_name == NULL || PyDict_SetItemString(kwargs, "name", py_name) < 0) {
      Py_XDECREF(py_name);
      set_python_error("load_architecture kwargs");
      goto done;
    }
    Py_DECREF(py_name);
  }
  if (func != NULL && args != NULL && kwargs != NULL) {
    result = PyObject_Call(func, args, kwargs);
    if (result == NULL) {
      set_python_error("domsleigh.load_architecture");
    }
  }
done:
  Py_XDECREF(kwargs);
  Py_XDECREF(args);
  Py_XDECREF(func);
  PyGILState_Release(gil);
  return wrap_object(result);
}

DomsleighHandle *domsleigh_load_processor(const char *processor,
                                          const char *variant,
                                          int rich,
                                          int strict) {
  PyGILState_STATE gil;
  PyObject *func = NULL;
  PyObject *args = NULL;
  PyObject *kwargs = NULL;
  PyObject *result = NULL;

  clear_error();
  if (processor == NULL) {
    set_error("processor is NULL");
    return NULL;
  }
  if (!ensure_python()) {
    return NULL;
  }
  gil = PyGILState_Ensure();
  func = module_function("load_processor");
  args = Py_BuildValue("(s)", processor);
  kwargs = Py_BuildValue("{s:O,s:O}", "rich", rich ? Py_True : Py_False,
                         "strict", strict ? Py_True : Py_False);
  if (kwargs != NULL && variant != NULL && variant[0] != '\0') {
    PyObject *py_variant = PyUnicode_FromString(variant);
    if (py_variant == NULL || PyDict_SetItemString(kwargs, "variant", py_variant) < 0) {
      Py_XDECREF(py_variant);
      set_python_error("load_processor kwargs");
      goto done;
    }
    Py_DECREF(py_variant);
  }
  if (func != NULL && args != NULL && kwargs != NULL) {
    result = PyObject_Call(func, args, kwargs);
    if (result == NULL) {
      set_python_error("domsleigh.load_processor");
    }
  }
done:
  Py_XDECREF(kwargs);
  Py_XDECREF(args);
  Py_XDECREF(func);
  PyGILState_Release(gil);
  return wrap_object(result);
}

static DomsleighHandle *load_plane(const char *function_name,
                                   const char *processor,
                                   const char *variant,
                                   int strict) {
  PyGILState_STATE gil;
  PyObject *func = NULL;
  PyObject *args = NULL;
  PyObject *kwargs = NULL;
  PyObject *result = NULL;

  clear_error();
  if (processor == NULL) {
    set_error("processor is NULL");
    return NULL;
  }
  if (!ensure_python()) {
    return NULL;
  }
  gil = PyGILState_Ensure();
  func = module_function(function_name);
  args = Py_BuildValue("(s)", processor);
  kwargs = Py_BuildValue("{s:O}", "strict", strict ? Py_True : Py_False);
  if (kwargs != NULL && variant != NULL && variant[0] != '\0') {
    PyObject *py_variant = PyUnicode_FromString(variant);
    if (py_variant == NULL || PyDict_SetItemString(kwargs, "variant", py_variant) < 0) {
      Py_XDECREF(py_variant);
      set_python_error("load plane kwargs");
      goto done;
    }
    Py_DECREF(py_variant);
  }
  if (func != NULL && args != NULL && kwargs != NULL) {
    result = PyObject_Call(func, args, kwargs);
    if (result == NULL) {
      set_python_error(function_name);
    }
  }
done:
  Py_XDECREF(kwargs);
  Py_XDECREF(args);
  Py_XDECREF(func);
  PyGILState_Release(gil);
  return wrap_object(result);
}

DomsleighHandle *domsleigh_load_pcps(const char *processor,
                                     const char *variant,
                                     int strict) {
  return load_plane("load_pcps", processor, variant, strict);
}

DomsleighHandle *domsleigh_load_pdps(const char *processor,
                                     const char *variant,
                                     int strict) {
  return load_plane("load_pdps", processor, variant, strict);
}

DomsleighHandle *domsleigh_load_richspec(const char *path) {
  PyGILState_STATE gil;
  PyObject *func = NULL;
  PyObject *arg = NULL;
  PyObject *result = NULL;

  clear_error();
  if (path == NULL) {
    set_error("path is NULL");
    return NULL;
  }
  if (!ensure_python()) {
    return NULL;
  }
  gil = PyGILState_Ensure();
  func = module_function("load_richspec");
  arg = PyUnicode_FromString(path);
  if (func != NULL && arg != NULL) {
    result = PyObject_CallFunctionObjArgs(func, arg, NULL);
    if (result == NULL) {
      set_python_error("domsleigh.load_richspec");
    }
  }
  Py_XDECREF(arg);
  Py_XDECREF(func);
  PyGILState_Release(gil);
  return wrap_object(result);
}

DomsleighHandle *domsleigh_request(const char *processor,
                                   const char *variant,
                                   const char *items_csv,
                                   const char *format,
                                   int strict) {
  PyGILState_STATE gil;
  PyObject *builder_type = NULL;
  PyObject *args = NULL;
  PyObject *kwargs = NULL;
  PyObject *builder = NULL;
  PyObject *items = NULL;
  PyObject *result = NULL;
  Py_ssize_t i;

  clear_error();
  if (processor == NULL) {
    set_error("processor is NULL");
    return NULL;
  }
  if (!ensure_python()) {
    return NULL;
  }
  gil = PyGILState_Ensure();
  builder_type = module_function("RequestBuilder");
  args = Py_BuildValue("(s)", processor);
  kwargs = PyDict_New();
  if (kwargs != NULL && variant != NULL && variant[0] != '\0') {
    PyObject *py_variant = PyUnicode_FromString(variant);
    if (py_variant == NULL || PyDict_SetItemString(kwargs, "variant", py_variant) < 0) {
      Py_XDECREF(py_variant);
      set_python_error("RequestBuilder kwargs");
      goto done;
    }
    Py_DECREF(py_variant);
  }
  if (builder_type == NULL || args == NULL || kwargs == NULL) {
    goto done;
  }
  builder = PyObject_Call(builder_type, args, kwargs);
  if (builder == NULL) {
    set_python_error("RequestBuilder");
    goto done;
  }
  if (format != NULL && format[0] != '\0') {
    PyObject *fmt = PyUnicode_FromString(format);
    PyObject *tmp = fmt == NULL ? NULL : PyObject_CallMethod(builder, "set_output_format", "O", fmt);
    Py_XDECREF(fmt);
    if (tmp == NULL) {
      set_python_error("RequestBuilder.set_output_format");
      goto done;
    }
    Py_DECREF(tmp);
  }
  items = csv_to_list(items_csv);
  if (items == NULL) {
    set_python_error("request item list");
    goto done;
  }
  for (i = 0; i < PyList_GET_SIZE(items); i++) {
    PyObject *item = PyList_GET_ITEM(items, i);
    PyObject *tmp = PyObject_CallMethod(builder, "add_output_item", "O", item);
    if (tmp == NULL) {
      set_python_error("RequestBuilder.add_output_item");
      goto done;
    }
    Py_DECREF(tmp);
  }
  if (strict) {
    PyObject *tmp = PyObject_CallMethod(builder, "set_strict", NULL);
    if (tmp == NULL) {
      set_python_error("RequestBuilder.set_strict");
      goto done;
    }
    Py_DECREF(tmp);
  }
  result = PyObject_CallMethod(builder, "run", NULL);
  if (result == NULL) {
    set_python_error("RequestBuilder.run");
  }

done:
  Py_XDECREF(items);
  Py_XDECREF(builder);
  Py_XDECREF(kwargs);
  Py_XDECREF(args);
  Py_XDECREF(builder_type);
  PyGILState_Release(gil);
  return wrap_object(result);
}

char *domsleigh_serialize(const DomsleighHandle *handle, const char *format) {
  PyGILState_STATE gil;
  PyObject *func = NULL;
  PyObject *kwargs = NULL;
  PyObject *result = NULL;
  char *out = NULL;
  const char *fmt = (format == NULL || format[0] == '\0') ? "json" : format;

  clear_error();
  if (handle == NULL || handle->object == NULL) {
    set_error("handle is NULL");
    return NULL;
  }
  if (!ensure_python()) {
    return NULL;
  }
  gil = PyGILState_Ensure();
  if (strcmp(fmt, "yaml") == 0 || strcmp(fmt, "yml") == 0) {
    func = import_function("domsleigh.serialize_yaml", "dumps");
  } else if (strcmp(fmt, "lua") == 0) {
    func = import_function("domsleigh.serialize_lua", "dumps");
  } else if (strcmp(fmt, "scheme") == 0 || strcmp(fmt, "scm") == 0) {
    func = import_function("domsleigh.serialize_scheme", "dumps");
  } else if (strcmp(fmt, "confuse") == 0 || strcmp(fmt, "cnf") == 0) {
    func = import_function("domsleigh.serialize_confuse", "dumps");
  } else if (strcmp(fmt, "dict") == 0) {
    result = PyObject_Repr(handle->object);
  } else {
    func = import_function("domsleigh.serialize_json", "dumps");
    kwargs = Py_BuildValue("{s:i}", "indent", 2);
  }
  if (func != NULL) {
    if (kwargs != NULL) {
      PyObject *args = PyTuple_Pack(1, handle->object);
      result = args == NULL ? NULL : PyObject_Call(func, args, kwargs);
      Py_XDECREF(args);
    } else {
      result = PyObject_CallFunctionObjArgs(func, handle->object, NULL);
    }
  }
  if (result == NULL) {
    set_python_error("serialize");
  } else {
    out = py_string_to_c(result);
    if (out == NULL) {
      set_python_error("serialize result");
    }
  }
  Py_XDECREF(result);
  Py_XDECREF(kwargs);
  Py_XDECREF(func);
  PyGILState_Release(gil);
  return out;
}

char *domsleigh_to_json(const DomsleighHandle *handle) {
  return domsleigh_serialize(handle, "json");
}

char *domsleigh_request_dump(const char *processor,
                             const char *variant,
                             const char *items_csv,
                             const char *format,
                             int strict) {
  DomsleighHandle *handle;
  char *out;

  handle = domsleigh_request(processor, variant, items_csv, format, strict);
  if (handle == NULL) {
    return NULL;
  }
  out = domsleigh_serialize(handle, format == NULL ? "json" : format);
  domsleigh_handle_free(handle);
  return out;
}

char *domsleigh_list_processors(void) {
  PyGILState_STATE gil;
  PyObject *func = NULL;
  PyObject *result = NULL;
  DomsleighHandle *handle;
  char *out = NULL;

  clear_error();
  if (!ensure_python()) {
    return NULL;
  }
  gil = PyGILState_Ensure();
  func = module_function("list_processors");
  if (func != NULL) {
    result = PyObject_CallFunctionObjArgs(func, NULL);
    if (result == NULL) {
      set_python_error("domsleigh.list_processors");
    }
  }
  Py_XDECREF(func);
  PyGILState_Release(gil);
  handle = wrap_object(result);
  if (handle != NULL) {
    out = domsleigh_to_json(handle);
    domsleigh_handle_free(handle);
  }
  return out;
}

char *domsleigh_discover_architectures(const char *root) {
  PyGILState_STATE gil;
  PyObject *func = NULL;
  PyObject *arg = NULL;
  PyObject *result = NULL;
  DomsleighHandle *handle;
  char *out = NULL;

  clear_error();
  if (root == NULL) {
    set_error("root is NULL");
    return NULL;
  }
  if (!ensure_python()) {
    return NULL;
  }
  gil = PyGILState_Ensure();
  func = module_function("discover_architectures");
  arg = PyUnicode_FromString(root);
  if (func != NULL && arg != NULL) {
    result = PyObject_CallFunctionObjArgs(func, arg, NULL);
    if (result == NULL) {
      set_python_error("domsleigh.discover_architectures");
    }
  }
  Py_XDECREF(arg);
  Py_XDECREF(func);
  PyGILState_Release(gil);
  handle = wrap_object(result);
  if (handle != NULL) {
    out = domsleigh_to_json(handle);
    domsleigh_handle_free(handle);
  }
  return out;
}

char *domsleigh_preprocess_text(const char *source,
                                size_t size,
                                const char *filename,
                                const char *include_paths_csv,
                                int strict) {
  PyGILState_STATE gil;
  PyObject *func = NULL;
  PyObject *text = NULL;
  PyObject *paths = NULL;
  PyObject *kwargs = NULL;
  PyObject *result = NULL;
  char *out = NULL;

  clear_error();
  if (!ensure_python()) {
    return NULL;
  }
  gil = PyGILState_Ensure();
  func = module_function("preprocess");
  text = unicode_from_buffer(source, size);
  paths = csv_to_list(include_paths_csv);
  kwargs = Py_BuildValue("{s:O,s:O}", "include_paths", paths ? paths : Py_None,
                         "strict", strict ? Py_True : Py_False);
  if (kwargs != NULL && filename != NULL && filename[0] != '\0') {
    PyObject *py_filename = PyUnicode_FromString(filename);
    if (py_filename == NULL || PyDict_SetItemString(kwargs, "filename", py_filename) < 0) {
      Py_XDECREF(py_filename);
      set_python_error("preprocess kwargs");
      goto done;
    }
    Py_DECREF(py_filename);
  }
  if (func != NULL && text != NULL && paths != NULL && kwargs != NULL) {
    PyObject *args = PyTuple_Pack(1, text);
    result = args == NULL ? NULL : PyObject_Call(func, args, kwargs);
    Py_XDECREF(args);
    if (result == NULL) {
      set_python_error("domsleigh.preprocess");
    } else {
      out = py_string_to_c(result);
    }
  }
done:
  Py_XDECREF(result);
  Py_XDECREF(kwargs);
  Py_XDECREF(paths);
  Py_XDECREF(text);
  Py_XDECREF(func);
  PyGILState_Release(gil);
  return out;
}

char *domsleigh_preprocess_file(const char *path,
                                const char *include_paths_csv,
                                int strict) {
  PyGILState_STATE gil;
  PyObject *func = NULL;
  PyObject *arg = NULL;
  PyObject *paths = NULL;
  PyObject *kwargs = NULL;
  PyObject *result = NULL;
  char *out = NULL;

  clear_error();
  if (path == NULL) {
    set_error("path is NULL");
    return NULL;
  }
  if (!ensure_python()) {
    return NULL;
  }
  gil = PyGILState_Ensure();
  func = module_function("preprocess_file");
  arg = PyUnicode_FromString(path);
  paths = csv_to_list(include_paths_csv);
  kwargs = Py_BuildValue("{s:O,s:O}", "include_paths", paths ? paths : Py_None,
                         "strict", strict ? Py_True : Py_False);
  if (func != NULL && arg != NULL && paths != NULL && kwargs != NULL) {
    PyObject *args = PyTuple_Pack(1, arg);
    result = args == NULL ? NULL : PyObject_Call(func, args, kwargs);
    Py_XDECREF(args);
    if (result == NULL) {
      set_python_error("domsleigh.preprocess_file");
    } else {
      out = py_string_to_c(result);
    }
  }
  Py_XDECREF(result);
  Py_XDECREF(kwargs);
  Py_XDECREF(paths);
  Py_XDECREF(arg);
  Py_XDECREF(func);
  PyGILState_Release(gil);
  return out;
}

char *domsleigh_preprocess(const char *source, const char *filename) {
  return domsleigh_preprocess_text(source, source == NULL ? 0 : strlen(source),
                                   filename, NULL, 0);
}

int domsleigh_write_file(const DomsleighHandle *handle,
                         const char *path,
                         const char *format) {
  char *text;
  FILE *file;
  size_t len;

  clear_error();
  if (path == NULL) {
    set_error("path is NULL");
    return DOMSLEIGH_ERR_ARGUMENT;
  }
  text = domsleigh_serialize(handle, format);
  if (text == NULL) {
    return DOMSLEIGH_ERR;
  }
  file = fopen(path, "wb");
  if (file == NULL) {
    set_error("could not open %s for writing", path);
    free(text);
    return DOMSLEIGH_ERR;
  }
  len = strlen(text);
  if (fwrite(text, 1, len, file) != len) {
    set_error("could not write %s", path);
    fclose(file);
    free(text);
    return DOMSLEIGH_ERR;
  }
  fclose(file);
  free(text);
  return DOMSLEIGH_OK;
}

void domsleigh_free_string(char *text) {
  free(text);
}
