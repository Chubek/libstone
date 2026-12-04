#ifndef XBIND_OCAML_RUNTIME_HPP
#define XBIND_OCAML_RUNTIME_HPP

namespace xbind::codegen::detail {
inline constexpr auto ocaml_integer_limits = R"C(
#define XBIND_OCAML_MIN(t) _Generic((t){0}, \
    char: CHAR_MIN, signed char: SCHAR_MIN, short: SHRT_MIN, int: INT_MIN, \
    long: LONG_MIN, long long: LLONG_MIN, unsigned char: 0, unsigned short: 0, \
    unsigned int: 0, unsigned long: 0, unsigned long long: 0)
#define XBIND_OCAML_MAX(t) _Generic((t){0}, \
    char: CHAR_MAX, signed char: SCHAR_MAX, short: SHRT_MAX, int: INT_MAX, \
    long: LONG_MAX, long long: LLONG_MAX, unsigned char: UCHAR_MAX, \
    unsigned short: USHRT_MAX, unsigned int: UINT_MAX, \
    unsigned long: ULONG_MAX, unsigned long long: ULLONG_MAX)
)C";

inline constexpr auto ocaml_integer_input = R"C(
static intmax_t xbind_ocaml_check_integer_input(intmax_t n, intmax_t min, uintmax_t max) {
    if (n < min || (n >= 0 && (uintmax_t)n > max))
        caml_invalid_argument("xbind: C integer argument out of range");
    return n;
}
)C";

inline constexpr auto ocaml_integer_output = R"C(
static intmax_t xbind_ocaml_check_signed_result(intmax_t n, intmax_t min, intmax_t max) {
    if (n < min || n > max) caml_failwith("xbind: C integer result out of range");
    return n;
}

static intmax_t xbind_ocaml_check_unsigned_result(uintmax_t n, uintmax_t max) {
    if (n > max) caml_failwith("xbind: C integer result out of range");
    return (intmax_t)n;
}
)C";

inline constexpr auto ocaml_float_input = R"C(
static double xbind_ocaml_check_float_input(double n, double max) {
    if (isfinite(n) && (n > max || n < -max))
        caml_invalid_argument("xbind: C floating-point argument out of range");
    return n;
}
)C";

inline constexpr auto ocaml_string_input = R"C(
/*
 * Use C-owned storage: a borrowed result may alias an input, and OCaml
 * allocations can move strings. The rooted custom block provides cleanup
 * even if boxing the result raises an OCaml exception.
 */
static void xbind_ocaml_free_strings(value owner) {
    char **slot = (char **)Data_custom_val(owner);
    free(*slot);
    *slot = NULL;
}

static struct custom_operations xbind_ocaml_string_storage = {
    "xbind.ocaml.temporary_strings", xbind_ocaml_free_strings,
    custom_compare_default, custom_hash_default, custom_serialize_default,
    custom_deserialize_default, custom_compare_ext_default, custom_fixed_length_default
};

static size_t xbind_ocaml_string_space(value text, size_t total) {
    size_t len = caml_string_length(text);
    if (memchr(String_val(text), '\0', len))
        caml_invalid_argument("xbind: embedded NUL in C string argument");
    if (len >= SIZE_MAX - total) caml_raise_out_of_memory();
    return total + len + 1;
}

static char *xbind_ocaml_copy_input(value text, char **next) {
    size_t size = caml_string_length(text) + 1;
    char *start = *next;
    memcpy(start, String_val(text), size);
    *next += size;
    return start;
}
)C";

inline constexpr auto ocaml_pointer_output = R"C(
static value xbind_ocaml_box_pointer(const volatile void *ptr) {
    const uintptr_t bits = (uintptr_t)ptr;
    intnat result;
    _Static_assert(sizeof(result) == sizeof(bits), "XBind nativeint/pointer size mismatch");
    memcpy(&result, &bits, sizeof(result));
    return caml_copy_nativeint(result);
}
)C";
} // namespace xbind::codegen::detail

#endif
