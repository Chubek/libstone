#ifndef SANDSTONE_GED_RUNTIME_HPP
#define SANDSTONE_GED_RUNTIME_HPP
#include <edir/EDIR.hpp>
#include <edir/relocation.hpp>
#include <edir/stream.hpp>
#include <memory>
#include <functional>
#include <filesystem>
namespace ged {
using edir::Bytes; using edir::Status; using edir::Profile; using edir::Context;
using edir::Binding; using edir::EncodeResult; using edir::DecodeResult;
struct Limits {
    std::size_t profiles=64, compiled_contexts=128, decode_cache_entries=0;
    std::size_t max_forms=16384, max_profile_bytes=8u<<20, max_stream_bytes=65536;
    bool byte_table=false;
};
struct CacheStats { std::uint64_t hits=0, misses=0, evictions=0; std::size_t entries=0; std::uint64_t table_hits=0; };
struct Provider {
    virtual ~Provider()=default;
    // Explicit, trusted external codec. Implementations must be thread safe.
    // Successful encodings and consumed decode bytes must match any fixed prefix.
    virtual EncodeResult encode(const Profile&,const Context&,const edir::Form&,
                                std::span<const std::uint64_t>) const=0;
    virtual DecodeResult decode(const Profile&,const Context&,const edir::Form&,
                                std::span<const std::uint8_t>) const=0;
};
class Session {
    struct State;
    std::shared_ptr<State> state_;
    explicit Session(std::shared_ptr<State>);
    friend class Runtime;
public:
    const Profile& profile() const noexcept;
    const Context& context() const noexcept;
    std::uint64_t revision() const noexcept;
    const edir::Codec& codec() const noexcept;
    EncodeResult encode(std::string_view,std::span<const std::uint64_t>) const;
    EncodeResult encode_mnemonic(std::string_view,std::span<const std::uint64_t>) const;
    EncodeResult encode_symbolic(std::string_view,std::span<const Binding>) const;
    DecodeResult decode(std::span<const std::uint8_t>) const;
    // External decoding is explicitly selected: a forward-only recipe cannot
    // be used to guess an instruction boundary or override EDIR precedence.
    DecodeResult decode_external(std::string_view,std::span<const std::uint8_t>) const;
    EncodeResult exact(const DecodeResult&) const;
    EncodeResult canonical(const DecodeResult&) const;
    EncodeResult relocate(const EncodeResult&,std::span<const Binding>,
                          std::uint64_t,const edir::SymbolResolver&) const;
    std::unique_ptr<edir::StreamDecoder> decoder(std::uint64_t offset=0) const;
    std::unique_ptr<edir::StreamEncoder> encoder(std::uint64_t offset=0) const;
    CacheStats cache_stats() const;
};
class Runtime {
    struct State;
    std::shared_ptr<State> state_;
public:
    explicit Runtime(Limits={});
    // Copies of Runtime share the registry. A Session is an owning immutable
    // snapshot (including providers) and survives replacement or removal.
    std::uint64_t install(Profile,bool replace=false);
    std::uint64_t load(const std::filesystem::path&,bool replace=false);
    std::uint64_t load_json(std::string_view,bool replace=false);
    std::uint64_t load_binary(std::span<const std::uint8_t>,bool replace=false);
    std::uint64_t derive(std::string_view,const edir::ProfileOverlay&);
    bool remove(std::string_view);
    std::vector<std::string> profiles() const;
    void register_provider(std::string,std::shared_ptr<const Provider>);
    bool unregister_provider(std::string_view);
    // External code is disabled by default even if a provider is registered.
    Session open(std::string_view,Context={},bool allow_external=false) const;
    const Limits& limits() const noexcept;
};
} // namespace ged
#endif
