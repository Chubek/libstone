#include "flate.hpp"

#include <ccamr/ccamr.hpp>
#include <zlib.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>

namespace quoinstone::postscript::detail {
namespace {

constexpr const char* budget_key = "postscript.session.flate_budget";
constexpr std::size_t stream_limit = 32;
constexpr std::size_t packet_size = 512;
// In the worst case a PNG tag is inserted for every input byte.
constexpr std::size_t max_encode_input = 2 * 65535;

struct Codec {
    Codec(FlateBudget& budget, bool decode) : budget(budget), decode(decode) {}
    ~Codec() {
        if (!initialized) return;
        if (decode)
            inflateEnd(&stream);
        else
            deflateEnd(&stream);
        --budget.active;
    }

    z_stream stream{};
    FlateBudget& budget;
    bool decode;
    bool initialized = false;
};

struct Handle {
    static constexpr std::uint32_t signature = 0x5053464c;
    std::uint32_t magic = signature;
    Codec* codec = nullptr;
};

void close_codec(void* payload) noexcept {
    auto& handle = *static_cast<Handle*>(payload);
    delete handle.codec;
    handle.codec = nullptr;
}

ccamr::ValueList failure(int status) {
    return {ccamr::Value(), ccamr::Value(status == Z_MEM_ERROR ? "limitcheck" : "ioerror")};
}

ccamr::ValueList open_codec(ccamr::State& state, std::span<const ccamr::Value> args,
                            ccamr::Span) {
    const auto* decode = args.size() == 2 ? args[0].as_boolean() : nullptr;
    const auto* effort = args.size() == 2 ? args[1].as_integer() : nullptr;
    const auto* entry = state.find_value(budget_key);
    const auto* budget_address = entry ? entry->as_light_userdata() : nullptr;
    if (!decode || !effort || *effort < -1 || *effort > 9 || !budget_address)
        throw std::runtime_error("invalid PostScript Flate open callback");
    auto& budget = *reinterpret_cast<FlateBudget*>(static_cast<std::uintptr_t>(*budget_address));
    if (budget.active == stream_limit) state.gc_heap()->collect();
    if (budget.active == stream_limit) return failure(Z_MEM_ERROR);
    auto codec = std::make_unique<Codec>(budget, *decode);
    const int status = *decode ? inflateInit(&codec->stream)
                               : deflateInit(&codec->stream, static_cast<int>(*effort));
    if (status != Z_OK) return failure(status);
    codec->initialized = true;
    ++budget.active;

    auto object = state.gc_heap()->make_userdata(sizeof(Handle));
    auto* userdata = ccamr::as_userdata_object(object);
    const Handle handle{Handle::signature, codec.release()};
    std::memcpy(userdata->data(), &handle, sizeof(handle));
    userdata->cleanup = &close_codec;
    return {object};
}

ccamr::ValueList process(ccamr::State&, std::span<const ccamr::Value> args, ccamr::Span) {
    auto* userdata = args.size() == 3 ? ccamr::as_userdata_object(args[0]) : nullptr;
    auto* handle = userdata ? userdata->as<Handle>() : nullptr;
    const auto* input = args.size() == 3 ? args[1].as_string() : nullptr;
    const auto* action = args.size() == 3 ? args[2].as_string() : nullptr;
    if (!handle || handle->magic != Handle::signature || !input || !action)
        throw std::runtime_error("invalid PostScript Flate processing callback");
    if (*action == "close") {
        close_codec(handle);
        return {ccamr::Value(true)};
    }
    if (!handle->codec) return failure(Z_STREAM_ERROR);
    const bool decode = handle->codec->decode;
    if (input->size() > (decode ? packet_size : max_encode_input))
        throw std::runtime_error("invalid PostScript Flate input size");
    const int mode = *action == "finish" ? Z_FINISH : *action == "flush" ? Z_SYNC_FLUSH : Z_NO_FLUSH;

    auto& stream = handle->codec->stream;
    stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(input->data()));
    stream.avail_in = static_cast<uInt>(input->size());
    std::array<unsigned char, packet_size> buffer;
    std::string output;
    int status;
    do {
        stream.next_out = buffer.data();
        stream.avail_out = static_cast<uInt>(buffer.size());
        status = decode ? inflate(&stream, Z_NO_FLUSH) : deflate(&stream, mode);
        if (status != Z_OK && status != Z_STREAM_END && status != Z_BUF_ERROR) {
            close_codec(handle);
            return failure(status);
        }
        output.append(reinterpret_cast<const char*>(buffer.data()), buffer.size() - stream.avail_out);
    } while (!decode && status == Z_OK && (stream.avail_in != 0 || stream.avail_out == 0));

    const bool eod = status == Z_STREAM_END;
    const auto consumed = static_cast<std::int64_t>(input->size() - stream.avail_in);
    const bool full = stream.avail_out == 0;
    stream.next_in = nullptr;
    stream.next_out = nullptr;
    if (!decode && (stream.avail_in != 0 || (mode == Z_FINISH && !eod))) {
        close_codec(handle);
        return failure(Z_STREAM_ERROR);
    }
    if (eod) close_codec(handle);
    return {ccamr::Value(std::move(output)), ccamr::Value(eod), ccamr::Value(consumed),
            ccamr::Value(full)};
}

// CCAMR exposes a registered name as a Lua global via its single-result
// registry, and calls the multi-result callback when one is registered too.
ccamr::Value require_multi(ccamr::State&, std::span<const ccamr::Value>, ccamr::Span) {
    throw std::logic_error("PostScript Flate callback requires multiple results");
}

} // namespace

void install_flate(ccamr::State& state, FlateBudget& budget) {
    const auto address = static_cast<ccamr::LightUserdata>(reinterpret_cast<std::uintptr_t>(&budget));
    if (!state.register_value(budget_key, ccamr::Value(address)) ||
        !state.register_function("ps_flate_open", &require_multi) ||
        !state.register_multi_function("ps_flate_open", &open_codec) ||
        !state.register_function("ps_flate_process", &require_multi) ||
        !state.register_multi_function("ps_flate_process", &process))
        throw std::runtime_error("unable to initialize PostScript Flate filters");
}

} // namespace quoinstone::postscript::detail
