#pragma once
#include <archbfo/archbfo.hpp>
#include <archlld/fixup.hpp>
#include <cstdint>
#include <filesystem>
#include <functional>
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
struct ImportBinding { std::string module,symbol; std::optional<unsigned> ordinal; Address slot{},address{}; bool delayed=false; };
struct PETLS {
    Bytes initial;
    Address zero_fill{},alignment=1,index_address{};
    std::optional<unsigned> index;
    std::vector<Address> callbacks;
};
enum class LifecycleKind { tls_callback, image_entry };
struct LifecycleEvent { LifecycleKind kind; Address address{}; };
struct Image {
    std::string format;
    Address preferred_base{},entry{};
    std::vector<Region> regions;
    std::vector<std::string> imports;
    bool position_independent=false;
    bool fixed_base=false;
    std::vector<ImportBinding> bindings;
    std::optional<PETLS> pe_tls;
    std::vector<LifecycleEvent> pe_attach;
    std::vector<Fixup> fixups;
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
        bool replace_=false;
    public:
        Address base()const noexcept{return base_;}
        std::uint64_t version()const noexcept{return generation_;}
        const Image& image()const noexcept{return image_;}
        std::string_view name()const noexcept{return name_;}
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
    Plan plan_replace(std::string name,const Image&,std::optional<Address> base={}) const;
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
Image prepare_pe(const archbfo::Object&,Address base,const GuestResolver&,std::optional<unsigned> tls_index);
struct PEModule { archbfo::Object object; Address base{}; std::optional<unsigned> tls_index; };
using PEModuleProvider=std::function<std::optional<PEModule>(std::string_view)>;
struct PEGraphPlan {
    std::vector<AddressSpace::Plan> plans;
    std::vector<std::string> dependency_order;
    std::vector<std::vector<PEExport>> exports;
};
// Module names are canonical ASCII lowercase. Provider is explicit, never a filesystem search.
PEGraphPlan prepare_pe_graph(AddressSpace&,std::string_view root_name,const PEModuleProvider&,const GuestResolver* external=nullptr);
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
