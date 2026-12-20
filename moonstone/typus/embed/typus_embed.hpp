#ifndef TYPUS_EMBED_HPP
#define TYPUS_EMBED_HPP
#include "typus_embed.h"
#include <stdexcept>
#include <string>
#include <utility>

namespace typus_embed {
class Session {
    typus_session *handle_ = nullptr;
    struct Result {
        typus_result value{};
        ~Result() { typus_result_dispose(&value); }
        Result() = default;
        Result(const Result&) = delete;
        Result& operator=(const Result&) = delete;
        void check(typus_status status) const {
            if (status != TYPUS_OK)
                throw std::runtime_error(value.error ? value.error : "Typus embedding error");
        }
    };
public:
    explicit Session(const std::string& sdk_directory, size_t fuel = 0) {
        Result r;
        r.check(typus_session_create(sdk_directory.c_str(), fuel, &handle_, &r.value));
    }
    ~Session() { typus_session_destroy(handle_); }
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    Session(Session&& other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}
    Session& operator=(Session&& other) noexcept {
        if (this != &other) {
            typus_session_destroy(handle_);
            handle_ = std::exchange(other.handle_, nullptr);
        }
        return *this;
    }
    void load_source(const std::string& source, const std::string& filename = "<inline>",
                     const std::string& base = "") {
        Result r;
        r.check(typus_load_source(handle_, source.c_str(), filename.c_str(),
                                  base.empty() ? nullptr : base.c_str(), &r.value));
    }
    void load_file(const std::string& filename) {
        Result r;
        r.check(typus_load_file(handle_, filename.c_str(), &r.value));
    }
    std::string infer(const std::string& expression) {
        Result r;
        r.check(typus_infer_core(handle_, expression.c_str(), &r.value));
        return r.value.json;
    }
    void verify(const std::string& expression, const std::string& expected) {
        Result r;
        r.check(typus_verify_core(handle_, expression.c_str(), expected.c_str(), &r.value));
    }
    std::string infer_object(const std::string& expression, const std::string& context = "Empty") {
        Result r;
        r.check(typus_infer_object(handle_, expression.c_str(), context.c_str(), &r.value));
        return r.value.json;
    }
    std::string verify_object(const std::string& expression, const std::string& expected,
                              const std::string& context = "Empty") {
        Result r;
        r.check(typus_verify_object(handle_, expression.c_str(), expected.c_str(), context.c_str(), &r.value));
        return r.value.json;
    }
    std::string request(const std::string& json) {
        Result r;
        r.check(typus_request(handle_, json.c_str(), &r.value));
        return r.value.json ? r.value.json : "";
    }
};
}
#endif
