#ifndef XBIND_NODEJS_RUNTIME_HPP
#define XBIND_NODEJS_RUNTIME_HPP

namespace xbind::codegen::detail {
inline constexpr auto nodejs_runtime = R"CPP(
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <vector>

namespace xb_nodejs {
enum class Kind { Number, Integer, BigInt, Boolean, String, Pointer };

struct TypeError : std::runtime_error { using std::runtime_error::runtime_error; };
struct RangeError : std::runtime_error { using std::runtime_error::runtime_error; };

void check(napi_status status) {
  if (status != napi_ok) throw std::runtime_error("Node-API operation failed");
}

template<class F> napi_value callback(napi_env env, F body) noexcept {
  auto report = [env](auto throw_error, const char* message) {
    bool pending = false;
    if (napi_is_exception_pending(env, &pending) == napi_ok && !pending)
      (void)throw_error(env, nullptr, message);
  };
  try { return body(); }
  catch (const TypeError& e) { report(napi_throw_type_error, e.what()); }
  catch (const RangeError& e) { report(napi_throw_range_error, e.what()); }
  catch (const std::exception& e) { report(napi_throw_error, e.what()); }
  catch (...) { report(napi_throw_error, "XBind native callback failed"); }
  return nullptr;
}

template<size_t N> void arguments(napi_env env, napi_callback_info info, napi_value (&argv)[N]) {
  size_t argc = N;
  check(napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr));
  if (argc != N - 1) throw TypeError("incorrect number of arguments");
}

template<class> struct Signature;
template<class R, class... A> struct Signature<R (*)(A...)> {
  using Args = std::tuple<A...>;
};
template<auto Function, size_t Index>
using Arg = std::tuple_element_t<Index, typename Signature<decltype(Function)>::Args>;

[[maybe_unused]] napi_valuetype type_of(napi_env env, napi_value value) {
  napi_valuetype type;
  check(napi_typeof(env, value, &type));
  return type;
}

template<class T>
constexpr bool integer = std::is_integral_v<T> && !std::is_same_v<T, bool> &&
                         sizeof(T) <= sizeof(uint64_t);
constexpr double max_safe_integer = 9007199254740991.0;

template<class T>
constexpr bool opaque_pointer = std::is_pointer_v<T> &&
    (std::is_object_v<std::remove_pointer_t<T>> || std::is_void_v<std::remove_pointer_t<T>>) &&
    !std::is_volatile_v<std::remove_pointer_t<T>> && !std::is_pointer_v<std::remove_pointer_t<T>>;

// Each exact C pointer type has its own identity within this loaded addon.
// Check it before extracting an address from an External supplied by JavaScript.
template<class T> static char pointer_identity;
template<class T> napi_type_tag pointer_tag() {
  return {static_cast<uint64_t>(reinterpret_cast<uintptr_t>(&pointer_identity<T>)),
          UINT64_C(0x5842696e644e6f64)};
}

template<Kind K, class T> class Input {
  T data{};
public:
  void read(napi_env env, napi_value value, [[maybe_unused]] bool nullable) {
    const auto type = type_of(env, value);
    if constexpr (K == Kind::Boolean) {
      static_assert(std::is_same_v<T, bool>, "boolean mapping requires C bool");
      if (type != napi_boolean) throw TypeError("expected a Boolean");
      check(napi_get_value_bool(env, value, &data));
    } else if constexpr (K == Kind::BigInt) {
      static_assert(integer<T>, "BigInt mapping requires a C integer");
      if (type != napi_bigint) throw TypeError("expected a BigInt");
      bool lossless = false;
      if constexpr (std::is_unsigned_v<T>) {
        uint64_t n;
        check(napi_get_value_bigint_uint64(env, value, &n, &lossless));
        if (!lossless || n > std::numeric_limits<T>::max()) throw RangeError("BigInt out of range");
        data = static_cast<T>(n);
      } else {
        int64_t n;
        check(napi_get_value_bigint_int64(env, value, &n, &lossless));
        if (!lossless || n < std::numeric_limits<T>::lowest() || n > std::numeric_limits<T>::max())
          throw RangeError("BigInt out of range");
        data = static_cast<T>(n);
      }
    } else if constexpr (K == Kind::Pointer) {
      static_assert(opaque_pointer<T>, "opaque mapping requires a C object or void pointer");
      if (nullable && type == napi_null) return;
      if (type != napi_external) throw TypeError("expected an XBind opaque handle");
      const auto tag = pointer_tag<T>();
      bool matches = false;
      check(napi_check_object_type_tag(env, value, &tag, &matches));
      if (!matches) throw TypeError("incompatible XBind opaque handle");
      void* pointer;
      check(napi_get_value_external(env, value, &pointer));
      data = static_cast<T>(pointer);
    } else {
      static_assert(integer<T> || (K == Kind::Number && std::is_floating_point_v<T> &&
                    std::numeric_limits<T>::digits <= std::numeric_limits<double>::digits),
                    "Number mapping requires a supported C arithmetic type");
      if (type != napi_number) throw TypeError("expected a Number");
      double n;
      check(napi_get_value_double(env, value, &n));
      if constexpr (integer<T>) {
        if (!std::isfinite(n) || std::trunc(n) != n || std::abs(n) > max_safe_integer ||
            n < static_cast<double>(std::numeric_limits<T>::lowest()) ||
            n > static_cast<double>(std::numeric_limits<T>::max()))
          throw RangeError("integer Number out of range");
      } else if (std::isfinite(n) &&
                 (n < std::numeric_limits<T>::lowest() || n > std::numeric_limits<T>::max())) {
        throw RangeError("floating-point Number out of range");
      }
      data = static_cast<T>(n);
    }
  }
  T get() const { return data; }
};

template<> class Input<Kind::String, const char*> {
  std::vector<char> data;
public:
  void read(napi_env env, napi_value value, bool nullable) {
    const auto type = type_of(env, value);
    if (nullable && type == napi_null) return;
    if (type != napi_string) throw TypeError("expected a String");
    size_t size;
    check(napi_get_value_string_utf8(env, value, nullptr, 0, &size));
    if (size >= data.max_size()) throw RangeError("C string too long");
    data.resize(size + 1);
    size_t copied;
    check(napi_get_value_string_utf8(env, value, data.data(), data.size(), &copied));
    if (copied != size) throw std::runtime_error("incomplete UTF-8 conversion");
    if (std::memchr(data.data(), 0, size)) throw TypeError("embedded NUL in C string");
  }
  const char* get() const { return data.empty() ? nullptr : data.data(); }
};

[[maybe_unused]] napi_value undefined(napi_env env) {
  napi_value result;
  check(napi_get_undefined(env, &result));
  return result;
}

template<Kind K, class T> napi_value output(napi_env env, T value, [[maybe_unused]] bool nullable) {
  napi_value result;
  if constexpr (K == Kind::Boolean) {
    static_assert(std::is_same_v<T, bool>, "boolean mapping requires C bool");
    check(napi_get_boolean(env, value, &result));
  } else if constexpr (K == Kind::BigInt) {
    static_assert(integer<T>, "BigInt mapping requires a C integer");
    if constexpr (std::is_unsigned_v<T>)
      check(napi_create_bigint_uint64(env, value, &result));
    else
      check(napi_create_bigint_int64(env, value, &result));
  } else if constexpr (K == Kind::String || K == Kind::Pointer) {
    if (!value) {
      if (!nullable) throw TypeError("native function returned an unexpected null pointer");
      check(napi_get_null(env, &result));
    } else if constexpr (K == Kind::String) {
      static_assert(std::is_same_v<T, const char*> || std::is_same_v<T, char*>,
                    "string mapping requires a C char pointer");
      check(napi_create_string_utf8(env, value, NAPI_AUTO_LENGTH, &result));
    } else {
      static_assert(opaque_pointer<T>, "opaque mapping requires a C object or void pointer");
      check(napi_create_external(env, const_cast<void*>(static_cast<const void*>(value)),
                                nullptr, nullptr, &result));
      const auto tag = pointer_tag<T>();
      check(napi_type_tag_object(env, result, &tag));
    }
  } else {
    static_assert(integer<T> || (K == Kind::Number && std::is_floating_point_v<T> &&
                  std::numeric_limits<T>::digits <= std::numeric_limits<double>::digits),
                  "Number mapping requires a supported C arithmetic type");
    double n = static_cast<double>(value);
    if constexpr (integer<T>)
      if (std::abs(n) > max_safe_integer) throw RangeError("integer result exceeds the safe Number range");
    check(napi_create_double(env, n, &result));
  }
  return result;
}

} // namespace xb_nodejs
)CPP";
} // namespace xbind::codegen::detail

#endif
