#include "domhttp/extens1bl_runtime.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <thread>
#include <utility>

namespace {

using domhttp::Extens1blLanguage;
using domhttp::Extens1blRuntime;
using domhttp::Request;
using domhttp::Response;

struct Script {
    Extens1blLanguage language;
    std::string_view name;
    std::string_view echo;
    std::string_view read_fields;
    std::string_view fail_after_responding;
    std::string_view missing_response;
    std::string_view rejected_header;
    std::string_view repeat_call;
    std::string_view bad_status;
};

constexpr Script scripts[] = {
    {
        Extens1blLanguage::ccamr, "ccamr",
        R"(return extens1bl("http.respond", 201, extens1bl("http.request_body")))",
        R"(
            extens1bl("http.response_header", "X-Mode", "old")
            extens1bl("http.response_header", "x-mode", "test")
            extens1bl("http.response_header", "content-type", "application/test")
            local body = extens1bl("http.request_method") .. "|" ..
                         extens1bl("http.request_path") .. "|" ..
                         extens1bl("http.request_header", "x-input") .. "|" ..
                         extens1bl("http.request_query", "q") .. "|" ..
                         extens1bl("http.request_param", "id") .. "|" ..
                         extens1bl("http.request_remote_addr") .. "|" ..
                         extens1bl("http.request_remote_port") .. "|" ..
                         extens1bl("http.request_query", "missing")
            return extens1bl("http.respond", 202, body)
        )",
        R"(extens1bl("http.respond", 201, "discard"); error("test failure"))",
        "return 1",
        R"(
            extens1bl("http.respond", 200, "discard")
            pcall(extens1bl, "http.response_header", "X-Mode", "bad\nvalue")
            return true
        )",
        "extens1bl('http.request_method')\n",
        "return extens1bl('http.respond', 199, 'bad status')",
    },
    {
        Extens1blLanguage::lazuli, "lazuli",
        R"(extens1bl("http.respond", 201, extens1bl("http.request_body")))",
        R"(
            extens1bl("http.response_header", "X-Mode", "old")
            extens1bl("http.response_header", "x-mode", "test")
            extens1bl("http.response_header", "content-type", "application/test")
            fields = [
              extens1bl("http.request_method"),
              extens1bl("http.request_path"),
              extens1bl("http.request_header", "x-input"),
              extens1bl("http.request_query", "q"),
              extens1bl("http.request_param", "id"),
              extens1bl("http.request_remote_addr"),
              extens1bl("http.request_remote_port"),
              extens1bl("http.request_query", "missing")
            ]
            extens1bl("http.respond", 202, fields.join("|"))
        )",
        R"(extens1bl("http.respond", 201, "discard"); raise "test failure")",
        "1",
        R"(
            extens1bl("http.respond", 200, "discard")
            begin
              extens1bl("http.response_header", "X-Mode", "bad\nvalue")
            rescue
              true
            end
        )",
        "extens1bl('http.request_method')\n",
        "extens1bl('http.respond', 199, 'bad status')",
    },
    {
        Extens1blLanguage::xtl, "xtl",
        "extens1bl http.respond 201 [extens1bl http.request_body]",
        R"(
            extens1bl http.response_header X-Mode old
            extens1bl http.response_header x-mode test
            extens1bl http.response_header content-type application/test
            set fields [list [extens1bl http.request_method] [extens1bl http.request_path] \
                [extens1bl http.request_header x-input] [extens1bl http.request_query q] \
                [extens1bl http.request_param id] [extens1bl http.request_remote_addr] \
                [extens1bl http.request_remote_port] [extens1bl http.request_query missing]]
            extens1bl http.respond 202 [join $fields |]
        )",
        "extens1bl http.respond 201 discard; error {test failure}",
        "set result 1",
        R"(
            extens1bl http.respond 200 discard
            catch {extens1bl http.response_header X-Mode "bad\nvalue"}
            set result 1
        )",
        "extens1bl http.request_method\n",
        "extens1bl http.respond 199 {bad status}",
    },
};

void check(bool success, std::string_view message) {
    if (!success) throw std::runtime_error(std::string(message));
}

Response run(Extens1blRuntime& runtime, const Request& request) {
    auto response = runtime.execute("test", request);
    check(response.has_value(), "loaded program returned no response");
    return std::move(*response);
}

void check_error(Extens1blRuntime& runtime, std::string_view source, const Request& request) {
    check(runtime.load_program("test", source), "could not load failure case");
    const auto response = run(runtime, request);
    check(response.status == 500 && response.body == "Internal script error",
          "script error did not yield a generic 500");
}

void test_runtime(Extens1blRuntime& runtime, const Script& script,
                  const std::filesystem::path& programs) {
    Request request;
    check(!runtime.has_program("test") && !runtime.execute("test", request),
          "missing program was found");
    const auto filename = "hello-" + runtime.name() + "." + runtime.name();
    std::ifstream example(programs / filename);
    check(example.good(), "could not open example program");
    const std::string example_source{std::istreambuf_iterator<char>(example), {}};
    check(runtime.load_program("test", example_source), "could not load example");
    const auto hello = run(runtime, request);
    check(hello.status == 200 && hello.body == "Hello, world!", "unexpected example response");
    request.query_params["name"] = "Alice";
    check(run(runtime, request).body == "Hello, Alice!", "example ignored the query argument");

    check(!runtime.load_program("", script.echo), "empty script name was accepted");
    check(!runtime.load_program("test", ""), "empty script was accepted");
    check(!runtime.load_program("test", std::string_view("script\0data", 11)),
          "NUL in source was accepted");
    check(!runtime.load_program("test", std::string(Extens1blRuntime::max_source_size + 1, ' ')),
          "oversized source was accepted");
    check(run(runtime, request).body == "Hello, Alice!", "failed reload replaced the example");

    request.method = "POST";
    request.path = "/item/42";
    request.headers["X-Input"] = "header";
    request.query_params["q"] = "query";
    request.route_params["id"] = "42";
    request.remote_addr = "127.0.0.1";
    request.remote_port = 8376;
    check(runtime.load_program("test", script.read_fields), "could not load request fields program");
    const auto fields = run(runtime, request);
    check(fields.status == 202 && fields.body == "POST|/item/42|header|query|42|127.0.0.1|8376|",
          "request fields did not cross the script boundary");
    check(fields.header("x-mode") == "test" && fields.header("content-type") == "application/test" &&
              fields.headers.size() == 2,
          "script did not replace response headers case-insensitively");

    check_error(runtime, script.fail_after_responding, request);
    check_error(runtime, script.missing_response, request);
    check_error(runtime, script.rejected_header, request);
    check_error(runtime, script.bad_status, request);
    std::string over_budget;
    for (int i = 0; i < 128; ++i) over_budget += script.repeat_call;
    over_budget += script.echo;
    check_error(runtime, over_budget, request);

    request.body.assign(Extens1blRuntime::max_source_size + 1, 'x');
    check_error(runtime, script.echo, request);
    request.body.assign("one\0two", 7);
    const auto echo = run(runtime, request);
    check(echo.status == 201 && echo.body == request.body, "binary request body did not round trip");
    check(echo.header("content-type") == "text/plain; charset=utf-8",
          "response headers carried over from a previous request");

    std::array<std::optional<Response>, 4> responses;
    {
        std::array<std::jthread, 4> workers;
        for (std::size_t i = 0; i < workers.size(); ++i) {
            workers[i] = std::jthread([&, i] {
                Request parallel_request;
                parallel_request.body = std::to_string(i);
                responses[i] = runtime.execute("test", parallel_request);
            });
        }
    }
    for (std::size_t i = 0; i < responses.size(); ++i) {
        check(responses[i] && responses[i]->status == 201 &&
                  responses[i]->body == std::to_string(i),
              "parallel requests did not get independent script sessions");
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: extens1bl_runtime_test PROGRAMS_DIRECTORY\n";
        return 1;
    }
    int available = 0;
    for (const auto& script : scripts) {
        Extens1blRuntime runtime(script.language);
        try {
            check(runtime.name() == script.name, "wrong runtime name");
            if (!runtime.available()) {
                check(!runtime.load_program("test", script.echo), "disabled runtime loaded a program");
                continue;
            }
            ++available;
            test_runtime(runtime, script, argv[1]);
        } catch (const std::exception& e) {
            std::cerr << script.name << ": " << e.what() << '\n';
            return 1;
        }
    }
    std::cout << available << " Extens1bl runtimes passed LibElvi program tests\n";
    return available ? 0 : 77;
}
