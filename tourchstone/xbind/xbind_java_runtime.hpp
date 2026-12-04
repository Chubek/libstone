#ifndef XBIND_JAVA_RUNTIME_HPP
#define XBIND_JAVA_RUNTIME_HPP

namespace xbind::codegen::detail {
inline constexpr auto java_runtime = R"CPP(
namespace {
void xb_throw(JNIEnv* env, const char* type, const char* message) {
    if (env->ExceptionCheck()) return;
    if (jclass exception = env->FindClass(type)) {
        env->ThrowNew(exception, message);
        env->DeleteLocalRef(exception);
    }
}

template<class T, bool = std::is_enum_v<T>> struct xb_base { using type = T; };
template<class T> struct xb_base<T, true> { using type = std::underlying_type_t<T>; };
template<class T> using xb_base_t = typename xb_base<T>::type;

template<class To, class From>
bool xb_convert_integer(From input, To& result) {
    using Source = xb_base_t<From>;
    using Target = xb_base_t<To>;
    static_assert(std::is_integral_v<Source> && !std::is_same_v<Source, bool> &&
                  std::is_integral_v<Target> && !std::is_same_v<Target, bool> &&
                  sizeof(Source) <= sizeof(uintmax_t) && sizeof(Target) <= sizeof(uintmax_t));
    const auto value = static_cast<Source>(input);
    if constexpr (std::is_signed_v<Source>) {
        if (value < 0) {
            if (!std::is_signed_v<Target> ||
                static_cast<intmax_t>(value) < static_cast<intmax_t>(std::numeric_limits<Target>::min()))
                return false;
            result = static_cast<To>(value);
            return true;
        }
    }
    if (static_cast<uintmax_t>(value) > static_cast<uintmax_t>(std::numeric_limits<Target>::max()))
        return false;
    result = static_cast<To>(value);
    return true;
}

template<class To, class From>
bool xb_convert_float(From input, To& result) {
    static_assert((std::is_same_v<To, float> || std::is_same_v<To, double>) &&
                  (std::is_same_v<From, float> || std::is_same_v<From, double>));
    if (std::isfinite(input) && std::abs(input) > std::numeric_limits<To>::max()) return false;
    result = static_cast<To>(input);
    return true;
}

template<class T>
bool xb_get_pointer(jlong bits, T& result) {
    static_assert(std::is_convertible_v<T, const volatile void*> && sizeof(uintptr_t) <= sizeof(jlong));
    const auto address = static_cast<uint64_t>(bits);
    if (address > std::numeric_limits<uintptr_t>::max()) return false;
    result = address ? reinterpret_cast<T>(static_cast<uintptr_t>(address)) : nullptr;
    return true;
}

template<class T>
jlong xb_put_pointer(T ptr) {
    static_assert(std::is_convertible_v<T, const volatile void*> && sizeof(uintptr_t) <= sizeof(jlong));
    return ptr ? std::bit_cast<jlong>(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(ptr))) : 0;
}
)CPP";

inline constexpr auto java_string_runtime = R"CPP(
// JNI's *StringUTF* functions use modified UTF-8. The C contract is standard
// UTF-8, so transcode through UTF-16 and keep native argument buffers alive
// until after any borrowed result has been copied back to Java.
[[maybe_unused]] bool xb_get_string(JNIEnv* env, jstring input, std::string& output) {
    const jsize length = env->GetStringLength(input);
    std::vector<jchar> text(static_cast<size_t>(length));
    if (length) env->GetStringRegion(input, 0, length, text.data());
    if (env->ExceptionCheck()) return false;
    for (size_t i = 0; i < text.size(); ++i) {
        unsigned int cp = text[i];
        if (cp >= 0xd800 && cp <= 0xdbff && i + 1 < text.size() &&
            text[i + 1] >= 0xdc00 && text[i + 1] <= 0xdfff) {
            cp = 0x10000 + ((cp - 0xd800) << 10) + (text[++i] - 0xdc00);
        }
        if (!cp || (cp >= 0xd800 && cp <= 0xdfff)) {
            xb_throw(env, "java/lang/IllegalArgumentException",
                     cp ? "xbind: unpaired surrogate in C string argument" : "xbind: embedded NUL in C string argument");
            return false;
        }
        if (cp < 0x80) {
            output.push_back(static_cast<char>(cp));
        } else {
            const int count = cp < 0x800 ? 1 : cp < 0x10000 ? 2 : 3;
            const unsigned int prefix = count == 1 ? 0xc0 : count == 2 ? 0xe0 : 0xf0;
            output.push_back(static_cast<char>(prefix | (cp >> (6 * count))));
            for (int j = count - 1; j >= 0; --j)
                output.push_back(static_cast<char>(0x80 | ((cp >> (6 * j)) & 0x3f)));
        }
    }
    return true;
}

[[maybe_unused]] jstring xb_put_string(JNIEnv* env, const char* input) {
    const auto* text = reinterpret_cast<const unsigned char*>(input);
    std::vector<jchar> output;
    while (*text) {
        const unsigned int lead = *text++;
        const int trailing = lead < 0x80 ? 0 : lead < 0xe0 ? 1 : lead < 0xf0 ? 2 : 3;
        const unsigned int minimum[] = {0, 0x80, 0x800, 0x10000};
        const unsigned int masks[] = {0x7f, 0x1f, 0x0f, 0x07};
        unsigned int cp = lead & masks[trailing];
        bool valid = lead < 0x80 || (lead >= 0xc2 && lead <= 0xf4);
        for (int i = 0; valid && i < trailing; ++i) {
            const unsigned int byte = *text;
            valid = (byte & 0xc0) == 0x80;
            if (valid) {
                ++text;
                cp = (cp << 6) | (byte & 0x3f);
            }
        }
        if (!valid || cp < minimum[trailing] || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) {
            xb_throw(env, "java/lang/IllegalStateException", "xbind: C string result is not UTF-8");
            return nullptr;
        }
        const size_t units = cp < 0x10000 ? 1 : 2;
        if (output.size() > static_cast<size_t>(std::numeric_limits<jsize>::max()) - units) {
            xb_throw(env, "java/lang/IllegalStateException", "xbind: C string result exceeds the Java size limit");
            return nullptr;
        }
        if (units == 2) {
            cp -= 0x10000;
            output.push_back(static_cast<jchar>(0xd800 | (cp >> 10)));
            cp = 0xdc00 | (cp & 0x3ff);
        }
        output.push_back(static_cast<jchar>(cp));
    }
    const jchar empty = 0;
    return env->NewString(output.empty() ? &empty : output.data(), static_cast<jsize>(output.size()));
}
)CPP";
} // namespace xbind::codegen::detail

#endif
