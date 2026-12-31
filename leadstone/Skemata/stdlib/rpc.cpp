#include "skemata/stdlib/rpc.hpp"

#include <algorithm>
#include <utility>

namespace skemata::rpc {
namespace {

constexpr std::string_view magic = "SKRP";
constexpr char version = 1;
constexpr char request_kind = 1;
constexpr char reply_kind = 2;
constexpr std::size_t id_offset = 8;

bool valid_method(std::string_view method)
{
    return !method.empty() && method.size() <= max_method_size &&
        std::all_of(method.begin(), method.end(), [](unsigned char ch) {
            return ch >= 0x21 && ch <= 0x7e;
        });
}

bool valid_status(Status status)
{
    return status >= Status::ok && status <= Status::resource_exhausted;
}

void append_uint(std::string& bytes, std::uint64_t value, unsigned width)
{
    for (unsigned index = width; index > 0; --index)
        bytes.push_back(static_cast<char>((value >> (8 * (index - 1))) & 0xff));
}

std::uint64_t read_uint(std::string_view bytes, std::size_t offset, std::size_t width)
{
    std::uint64_t value = 0;
    for (unsigned char byte : bytes.substr(offset, width))
        value = (value << 8) | byte;
    return value;
}

bool matches_prefix(std::string_view frame, char kind)
{
    return frame.size() >= 6 && frame.starts_with(magic) &&
        frame[4] == version && frame[5] == kind;
}

struct Frame {
    Status status;
    std::uint64_t id;
    std::string_view method;
    std::string_view payload;
};

void validate(char kind, const Frame& frame)
{
    if (frame.payload.size() > max_payload_size)
        throw ProtocolError("RPC payload exceeds the size limit");
    if (kind == request_kind) {
        if (frame.status != Status::ok || frame.id == 0 || !valid_method(frame.method))
            throw ProtocolError("Invalid RPC request fields");
    } else if (!valid_status(frame.status) || !frame.method.empty() ||
               (frame.id == 0 && frame.status != Status::bad_request)) {
        throw ProtocolError("Invalid RPC reply fields");
    }
}

std::string encode(char kind, const Frame& frame)
{
    validate(kind, frame);
    std::string bytes;
    bytes.reserve(frame_header_size + frame.method.size() + frame.payload.size());
    bytes.append(magic);
    bytes.push_back(version);
    bytes.push_back(kind);
    append_uint(bytes, static_cast<std::uint16_t>(frame.status), 2);
    append_uint(bytes, frame.id, 8);
    append_uint(bytes, frame.method.size(), 2);
    append_uint(bytes, frame.payload.size(), 4);
    bytes.append(frame.method);
    bytes.append(frame.payload);
    return bytes;
}

Frame decode(char kind, std::string_view bytes)
{
    if (bytes.size() < frame_header_size || bytes.size() > max_frame_size || !matches_prefix(bytes, kind))
        throw ProtocolError("Invalid RPC header");
    const auto method_size = read_uint(bytes, 16, 2);
    const auto payload_size = read_uint(bytes, 18, 4);
    if (method_size > max_method_size || payload_size > max_payload_size ||
        method_size + payload_size != bytes.size() - frame_header_size)
        throw ProtocolError("Invalid RPC frame length");

    Frame frame{static_cast<Status>(read_uint(bytes, 6, 2)), read_uint(bytes, id_offset, 8),
        bytes.substr(frame_header_size, method_size),
        bytes.substr(frame_header_size + method_size, payload_size)};
    validate(kind, frame);
    return frame;
}

} // namespace

std::string encode_request(const Request& request)
{
    return encode(request_kind, {Status::ok, request.id, request.method, request.payload});
}

std::string encode_reply(const Reply& reply)
{
    return encode(reply_kind, {reply.result.status, reply.id, {}, reply.result.payload});
}

Request decode_request(std::string_view bytes)
{
    const auto frame = decode(request_kind, bytes);
    return {frame.id, std::string(frame.method), std::string(frame.payload)};
}

Reply decode_reply(std::string_view bytes)
{
    const auto frame = decode(reply_kind, bytes);
    return {frame.id, {frame.status, std::string(frame.payload)}};
}

void Dispatcher::register_method(std::string name, Handler handler)
{
    if (!valid_method(name) || !handler)
        throw std::invalid_argument("Invalid RPC method registration");
    if (!methods_.try_emplace(std::move(name), std::move(handler)).second)
        throw std::invalid_argument("RPC method already registered");
}

std::string Dispatcher::dispatch(std::string_view bytes) const
{
    Frame request{};
    try {
        request = decode(request_kind, bytes);
    } catch (const ProtocolError&) {
        const auto id = bytes.size() >= id_offset + 8 && matches_prefix(bytes, request_kind)
            ? read_uint(bytes, id_offset, 8) : 0;
        return encode_reply({id, {Status::bad_request, "Malformed RPC request"}});
    }

    const auto method = methods_.find(request.method);
    if (method == methods_.end())
        return encode_reply({request.id, {Status::method_not_found, "Unknown RPC method"}});

    Result result;
    try {
        result = method->second(request.payload);
    } catch (...) {
        return encode_reply({request.id, {Status::internal_error, "RPC handler failed"}});
    }
    if (!valid_status(result.status))
        return encode_reply({request.id, {Status::internal_error, "Invalid RPC handler status"}});
    if (result.payload.size() > max_payload_size)
        return encode_reply({request.id, {Status::resource_exhausted, "RPC reply exceeds the size limit"}});
    return encode_reply({request.id, std::move(result)});
}

Client::Client(Exchange exchange) : exchange_(std::move(exchange))
{
    if (!exchange_)
        throw std::invalid_argument("RPC exchange is required");
}

Result Client::call(std::string_view method, std::string_view payload)
{
    const auto id = next_id_++;
    if (next_id_ == 0)
        next_id_ = 1;
    const auto request = encode(request_kind, {Status::ok, id, method, payload});
    auto reply = decode_reply(exchange_(request));
    if (reply.id != id)
        throw ProtocolError("RPC reply id does not match the request");
    return std::move(reply.result);
}

} // namespace skemata::rpc
