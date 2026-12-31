#pragma once
#include <archbfo/archbfo.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include <map>

namespace archlld::loader {
using Address=std::uint64_t;
using Bytes=archbfo::Bytes;
enum Permission : unsigned { read_permission=1,write_permission=2,execute_permission=4 };
struct Region { Address address{},size{}; unsigned permissions{}; Bytes contents; };
struct ImportBinding { std::string module,symbol; std::optional<unsigned> ordinal; Address slot{},address{}; };
struct Image {
    std::string format;
    Address preferred_base{},entry{};
    std::vector<Region> regions;
    std::vector<std::string> imports;
    bool position_independent=false;
    bool fixed_base=false;
    std::vector<ImportBinding> bindings;
};
// Metadata/segment inspection only; no relocations or imports are bound here.
Image inspect(const archbfo::Object&);
class AddressSpace {
    struct Entry;
    mutable std::mutex mutex_;
    std::shared_ptr<const int> identity_=std::make_shared<const int>(0);
    std::uint64_t generation_=0;
    std::map<std::string,std::shared_ptr<const Entry>,std::less<>> entries_;
public:
    class Plan {
        friend class AddressSpace;
        std::weak_ptr<const int> owner_;
        std::uint64_t generation_{};
        std::string name_;
        Image image_;
        Address base_{};
    public:
        Address base()const noexcept{return base_;}
        std::uint64_t version()const noexcept{return generation_;}
    };
    class Lease {
        friend class AddressSpace;
        std::shared_ptr<const Entry> entry_;
        explicit Lease(std::shared_ptr<const Entry> e):entry_(std::move(e)){}
    public:
        const Image& image()const;
        Address base()const;
        std::string name()const;
        std::uint64_t version()const;
    };
    Plan plan(std::string name,const Image&,std::optional<Address> base={}) const;
    void commit(const Plan&);
    void commit_batch(std::span<const Plan> plans);
    Lease lease(std::string_view)const;
    void unload(std::string_view);
    std::uint64_t version()const;
    static Bytes read(const Lease&,Address address,std::size_t count);
};
// A provider may implement a guest ABI resolver. Its results are explicit
// addresses, never implicitly cast to native host function pointers.
class GuestResolver {
public:
    virtual ~GuestResolver()=default;
    virtual std::optional<Address> resolve(std::string_view module,std::string_view symbol)const=0;
    virtual std::optional<Address> resolve_ordinal(std::string_view module,unsigned ordinal)const;
};
struct PEExport {
    std::uint32_t ordinal{};
    std::string name,forwarder;
    Address rva{};
};
std::vector<PEExport> pe_exports(const archbfo::Object&);
// Checked PE32/PE64 guest rebase and IAT binding, without host execution.
Image prepare_pe(const archbfo::Object&,Address base,const GuestResolver&);
class HostMapping {
    struct State;
    std::shared_ptr<State> state_;
public:
    // Maps a lease into anonymous, page-separated protected host memory. No
    // fixups, entry call, TLS setup or foreign ABI resolution are attempted.
    static HostMapping map(const AddressSpace::Lease&,bool permit_execute=false);
    const std::byte* host_address(Address guest,std::size_t count=1)const;
};
class SystemLibrary {
    struct State;
    std::shared_ptr<State> state_;
public:
    class SymbolLease {
        friend class SystemLibrary;
        std::shared_ptr<State> state_;
        void* address_{};
    public:
        void* address()const noexcept{return address_;}
    };
    static SystemLibrary open(const std::filesystem::path&);
    SymbolLease symbol(std::string_view)const;
};
}
