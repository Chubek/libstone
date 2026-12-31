#include "skemata/stdlib/nng.hpp"

#include <iostream>

#ifdef SKEMATA_TEST_NNG
#include <future>
#endif

namespace {

using namespace skemata::rpc;
const std::string binary{"\0\xff\x80", 3};

void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

template<class Exception, class Action>
void require_throws(Action action, const char* message)
{
    try {
        action();
    } catch (const Exception&) {
        return;
    }
    throw std::runtime_error(message);
}

void test_frames()
{
    const Request request{0x0102030405060708, "echo", binary};
    const std::string encoded = encode_request(request);
    const std::string expected{
        "SKRP\x01\x01\x00\x00\x01\x02\x03\x04\x05\x06\x07\x08\x00\x04\x00\x00\x00\x03"
        "echo\x00\xff\x80", 29};
    require(encoded == expected, "wrong v1 request layout");
    const Request decoded = decode_request(encoded);
    require(decoded.id == request.id && decoded.method == request.method &&
        decoded.payload == request.payload, "request roundtrip failed");

    const Reply reply = decode_reply(encode_reply({request.id, {Status::invalid_argument, binary}}));
    require(reply.id == request.id && reply.result.status == Status::invalid_argument &&
        reply.result.payload == binary, "reply roundtrip failed");

    for (std::size_t length = 0; length < encoded.size(); ++length)
        require_throws<ProtocolError>([&] { decode_request(std::string_view(encoded).substr(0, length)); },
            "truncated request accepted");
    require_throws<ProtocolError>([&] { decode_request(encoded + "extra"); }, "trailing bytes accepted");
    require_throws<ProtocolError>([&] { decode_reply(encoded); }, "request accepted as a reply");
    require_throws<ProtocolError>([] { encode_request({0, "echo", {}}); }, "zero request id accepted");
    require_throws<ProtocolError>([] { encode_request({1, "bad\nname", {}}); }, "invalid name accepted");
    require_throws<ProtocolError>([] { encode_reply({0, {}}); }, "zero successful reply id accepted");

    const auto full = encode_request({1, std::string(max_method_size, 'a'),
        std::string(max_payload_size, '\0')});
    require(full.size() == max_frame_size && decode_request(full).payload.size() == max_payload_size,
        "valid maximum-sized frame rejected");
    require_throws<ProtocolError>([] { encode_request({1, "echo", std::string(max_payload_size + 1, '\0')}); },
        "oversized payload accepted");

    std::string invalid = encoded;
    invalid[4] = 2;
    require_throws<ProtocolError>([&] { decode_request(invalid); }, "unsupported version accepted");
    invalid = encoded;
    invalid[18] = static_cast<char>(0xff);
    require_throws<ProtocolError>([&] { decode_request(invalid); }, "oversized payload length accepted");
}

void register_echo(Dispatcher& dispatcher)
{
    dispatcher.register_method("echo", [](std::string_view payload) {
        return Result{Status::ok, std::string(payload)};
    });
}

void test_dispatch()
{
    Dispatcher dispatcher;
    register_echo(dispatcher);
    require_throws<std::invalid_argument>([&] { register_echo(dispatcher); }, "duplicate method accepted");
    dispatcher.register_method("fail", [](std::string_view) {
        return Result{Status::invalid_argument, "method diagnostic"};
    });
    dispatcher.register_method("throw", [](std::string_view) -> Result {
        throw std::runtime_error("private error");
    });
    dispatcher.register_method("oversized", [](std::string_view) {
        return Result{Status::ok, std::string(max_payload_size + 1, '\0')};
    });
    dispatcher.register_method("bad-status", [](std::string_view) {
        return Result{static_cast<Status>(0xffff), {}};
    });

    std::uint64_t next_id = 1;
    Client client([&](std::string_view frame) {
        require(decode_request(frame).id == next_id++, "wrong client request id");
        return dispatcher.dispatch(frame);
    });
    const Result echo = client.call("echo", binary);
    require(echo.status == Status::ok && echo.payload == binary, "binary RPC failed");
    require(client.call("missing").status == Status::method_not_found, "unknown method not rejected");
    const Result fail = client.call("fail");
    require(fail.status == Status::invalid_argument && fail.payload == "method diagnostic",
        "application error not propagated");
    const Result failure = client.call("throw");
    require(failure.status == Status::internal_error && failure.payload == "RPC handler failed",
        "handler exception not contained");
    require(client.call("oversized").status == Status::resource_exhausted, "oversized reply not rejected");
    require(client.call("bad-status").status == Status::internal_error, "invalid handler status not rejected");

    const auto valid = encode_request({97, "echo", "x"});
    Reply malformed = decode_reply(dispatcher.dispatch(std::string_view(valid).substr(0, valid.size() - 1)));
    require(malformed.id == 97 && malformed.result.status == Status::bad_request,
        "malformed request not rejected with its id");
    malformed = decode_reply(dispatcher.dispatch("garbage"));
    require(malformed.id == 0 && malformed.result.status == Status::bad_request, "missing-id error failed");

    Client wrong_id([](std::string_view) { return encode_reply({2, {}}); });
    require_throws<ProtocolError>([&] { wrong_id.call("echo"); }, "mismatched reply id accepted");

    if (!nng_available()) {
        require_throws<TransportError>([] { NngClient client("inproc://skemata"); }, "NNG client constructed");
        require_throws<TransportError>([] { NngServer server("inproc://skemata"); }, "NNG server constructed");
    }
}

#ifdef SKEMATA_TEST_NNG
void test_nng()
{
    using namespace std::chrono_literals;
    constexpr std::string_view url = "inproc://skemata-stdlib-test";
    require(nng_available(), "NNG backend missing");

    Dispatcher dispatcher;
    register_echo(dispatcher);
    const std::string max_method(max_method_size, 'a');
    dispatcher.register_method(max_method, [](std::string_view payload) {
        return Result{Status::ok, std::string(payload)};
    });
    {
        NngServer idle(url, 20ms);
        require(!idle.serve_once(dispatcher), "idle REP did not time out");
    }

    NngServer server(url, 3s);
    NngClient client(url, 3s);
    auto serve = std::async(std::launch::async, [&] {
        for (int request = 0; request < 3; ++request)
            require(server.serve_once(dispatcher), "NNG server timed out");
    });
    const Result echo = client.call("echo", binary);
    require(echo.status == Status::ok && echo.payload == binary, "NNG binary RPC failed");
    require(client.call("missing").status == Status::method_not_found, "NNG did not propagate status");
    const std::string max_payload(max_payload_size, '\0');
    const Result full = client.call(max_method, max_payload);
    require(full.status == Status::ok && full.payload == max_payload, "NNG full-size RPC failed");
    serve.get();

    NngClient disconnected("inproc://skemata-stdlib-test-no-peer", 20ms);
    require_throws<TransportError>([&] { disconnected.call("echo"); }, "disconnected NNG call succeeded");
}
#endif

} // namespace

int main(int argc, char**)
{
    try {
#ifdef SKEMATA_TEST_NNG
        if (argc > 1) {
            test_nng();
            return 0;
        }
#else
        (void)argc;
#endif
        test_frames();
        test_dispatch();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
