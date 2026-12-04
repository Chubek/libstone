#ifndef XBIND_NATIVE_RUNTIME_HPP
#define XBIND_NATIVE_RUNTIME_HPP

namespace xbind::detail {
// Emitted into the extension translation unit, with internal linkage.
inline constexpr auto native_common = R"CPP(
#include <cmath>
#include <cstring>
#include <limits>

namespace {
template<class T, bool = std::is_enum_v<T>> struct xb_base { using type = T; };
template<class T> struct xb_base<T, true> { using type = std::underlying_type_t<T>; };
template<class T> using xb_integer_base = typename xb_base<T>::type;

template<class T> bool xb_fits_float(double value) {
  static_assert(std::is_floating_point_v<T>);
  return !std::isfinite(value) ||
         (value >= std::numeric_limits<T>::lowest() && value <= std::numeric_limits<T>::max());
}

template<class T> double xb_as_double(T value) {
  static_assert(std::is_floating_point_v<T> &&
                std::numeric_limits<T>::max_exponent <= std::numeric_limits<double>::max_exponent);
  return static_cast<double>(value);
}
)CPP";

inline constexpr auto python_runtime = R"CPP(
template<class T> T xb_get_integer(PyObject* value) {
  using B = xb_integer_base<T>;
  static_assert(std::is_integral_v<B> && sizeof(B) <= sizeof(long long));
  if (!pyconv_long_check(value) || pyconv_bool_check(value)) {
    PyErr_SetString(PyExc_TypeError, "expected int");
    return {};
  }
  if constexpr (std::is_unsigned_v<B>) {
    auto n = pyconv_long_as_ulonglong(value);
    if (!PyErr_Occurred() && n <= std::numeric_limits<B>::max()) return static_cast<T>(n);
  } else {
    auto n = pyconv_long_as_longlong(value);
    if (!PyErr_Occurred() && n >= std::numeric_limits<B>::lowest() &&
        n <= std::numeric_limits<B>::max()) return static_cast<T>(n);
  }
  if (!PyErr_Occurred()) PyErr_SetString(PyExc_OverflowError, "integer out of range");
  return {};
}

template<class T> PyObject* xb_put_integer(T value) {
  using B = xb_integer_base<T>;
  static_assert(std::is_integral_v<B> && sizeof(B) <= sizeof(long long));
  if constexpr (std::is_unsigned_v<B>) return pyconv_long_from_ulonglong(static_cast<B>(value));
  else return pyconv_long_from_longlong(static_cast<B>(value));
}

template<class T> T xb_get_number(PyObject* value) {
  if (!pyconv_float_check(value) && (!pyconv_long_check(value) || pyconv_bool_check(value))) {
    PyErr_SetString(PyExc_TypeError, "expected float or int");
    return {};
  }
  double n = pyconv_float_as_double(value);
  if (PyErr_Occurred()) return {};
  if (xb_fits_float<T>(n)) return static_cast<T>(n);
  PyErr_SetString(PyExc_OverflowError, "floating-point value out of range");
  return {};
}

template<class T> PyObject* xb_put_number(T value) {
  return pyconv_float_from_double(xb_as_double(value));
}

template<class T> T xb_get_boolean(PyObject* value) {
  static_assert(std::is_same_v<std::remove_cv_t<T>, bool>);
  if (!pyconv_bool_check(value)) PyErr_SetString(PyExc_TypeError, "expected bool");
  return value == Py_True;
}

template<class T> PyObject* xb_put_boolean(T value) {
  static_assert(std::is_same_v<std::remove_cv_t<T>, bool>);
  return pyconv_bool_from_long(value);
}

[[maybe_unused]] const char* xb_get_string(PyObject* value, bool nullable) {
  if (nullable && value == Py_None) return nullptr;
  Py_ssize_t size = 0;
  const char* text = PyUnicode_AsUTF8AndSize(value, &size);
  if (text && std::memchr(text, 0, static_cast<size_t>(size))) {
    PyErr_SetString(PyExc_ValueError, "embedded NUL in C string");
    return nullptr;
  }
  return text;
}

[[maybe_unused]] PyObject* xb_put_string(const char* value) {
  return value ? PyUnicode_FromString(value) : Py_NewRef(Py_None);
}

template<class T> T xb_get_pointer(PyObject* value, bool nullable, const char* name) {
  if (nullable && value == Py_None) return nullptr;
  return static_cast<T>(PyCapsule_GetPointer(value, name));
}

template<class T> PyObject* xb_put_pointer(T value, const char* name) {
  if (!value) return Py_NewRef(Py_None);
  return PyCapsule_New(const_cast<void*>(static_cast<const void*>(value)), name, nullptr);
}
)CPP";

inline constexpr auto ruby_runtime = R"CPP(
template<class T> T xb_get_integer(VALUE value) {
  using B = xb_integer_base<T>;
  static_assert(std::is_integral_v<B> && sizeof(B) <= sizeof(long long));
  if (!RB_INTEGER_TYPE_P(value)) rb_raise(rb_eTypeError, "expected Integer");
  if constexpr (std::is_unsigned_v<B>) {
    unsigned long long n = 0;
    int status = rb_integer_pack(value, &n, 1, sizeof(n), 0, INTEGER_PACK_NATIVE_BYTE_ORDER);
    if (status < 0 || status > 1 || n > std::numeric_limits<B>::max())
      rb_raise(rb_eRangeError, "integer out of range");
    return static_cast<T>(n);
  } else {
    auto n = rubyconv_to_int64(value);
    if (n < std::numeric_limits<B>::lowest() || n > std::numeric_limits<B>::max())
      rb_raise(rb_eRangeError, "integer out of range");
    return static_cast<T>(n);
  }
}

template<class T> VALUE xb_put_integer(T value) {
  using B = xb_integer_base<T>;
  static_assert(std::is_integral_v<B> && sizeof(B) <= sizeof(long long));
  if constexpr (std::is_unsigned_v<B>) return ULL2NUM(static_cast<B>(value));
  else return rubyconv_from_int64(static_cast<B>(value));
}

template<class T> T xb_get_number(VALUE value) {
  if (!RB_TYPE_P(value, T_FLOAT) && !RB_INTEGER_TYPE_P(value))
    rb_raise(rb_eTypeError, "expected Float or Integer");
  double n = rubyconv_to_double(value);
  if ((RB_INTEGER_TYPE_P(value) && !std::isfinite(n)) || !xb_fits_float<T>(n))
    rb_raise(rb_eRangeError, "floating-point value out of range");
  return static_cast<T>(n);
}

template<class T> VALUE xb_put_number(T value) {
  return rubyconv_from_double(xb_as_double(value));
}

template<class T> T xb_get_boolean(VALUE value) {
  static_assert(std::is_same_v<T, bool>);
  if (value != Qtrue && value != Qfalse) rb_raise(rb_eTypeError, "expected true or false");
  return value == Qtrue;
}

template<class T> VALUE xb_put_boolean(T value) {
  static_assert(std::is_same_v<T, bool>);
  return rubyconv_from_boolean(value);
}

// Keep the Ruby string rooted and take its byte pointer only after all
// argument conversions, which may allocate or trigger GC compaction.
[[maybe_unused]] VALUE xb_get_string(VALUE value, bool nullable) {
  if (nullable && NIL_P(value)) return value;
  Check_Type(value, T_STRING);
  StringValueCStr(value);
  return value;
}

[[maybe_unused]] const char* xb_string_data(VALUE value) {
  return NIL_P(value) ? nullptr : rubyconv_string_data(value);
}

[[maybe_unused]] VALUE xb_put_string(const char* value) {
  return value ? rb_utf8_str_new_cstr(value) : Qnil;
}

template<class T> const rb_data_type_t xb_pointer_type = [] {
  rb_data_type_t type{};
  type.wrap_struct_name = "XBind opaque pointer";
  return type;
}();

template<class T> T xb_get_pointer(VALUE value, bool nullable) {
  if (nullable && NIL_P(value)) return nullptr;
  return static_cast<T>(rb_check_typeddata(value, &xb_pointer_type<T>));
}

template<class T> VALUE xb_put_pointer(T value) {
  if (!value) return Qnil;
  return TypedData_Wrap_Struct(rb_cObject, &xb_pointer_type<T>,
                               const_cast<void*>(static_cast<const void*>(value)));
}
)CPP";
} // namespace xbind::detail

#endif
