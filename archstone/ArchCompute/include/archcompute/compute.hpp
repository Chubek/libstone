#pragma once
#include "compute.h"
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>
struct evt_loop;
namespace archcompute {
using Word=std::uint32_t;
using Words=std::vector<Word>;
using Type=ac_type;
using Op=ac_op;
constexpr std::uint64_t integer_ops =
    AC_OP_BIT(AC_ADD)|AC_OP_BIT(AC_SUB)|AC_OP_BIT(AC_MUL)|AC_OP_BIT(AC_AND)|
    AC_OP_BIT(AC_OR)|AC_OP_BIT(AC_XOR)|AC_OP_BIT(AC_MIN)|AC_OP_BIT(AC_MAX)|AC_OP_BIT(AC_SUM);
constexpr std::uint64_t float_ops=AC_OP_BIT(AC_ADD)|AC_OP_BIT(AC_SUB)|AC_OP_BIT(AC_MUL);
struct Resource {
    std::string id, domain, label;
    ac_kind kind{AC_CPU}; ac_access access{AC_RUNTIME};
    std::uint64_t type_mask{AC_TYPE_BIT(AC_U32)}, op_mask{integer_ops};
    std::uint64_t memory_bytes{64u<<20}, max_words{1u<<20};
    double latency_ns{1000}, ns_per_word{10}, transfer_ns_per_word{};
};
// Static hardware description only: parsing or validating this structure does
// not open a device, authorize I/O, or register an executable provider.
struct RegisterBlock {
    std::string name;
    std::uint64_t offset{}, size{}, alignment{};
};
struct CommandPacket {
    std::string name;
    std::uint64_t size{}, alignment{};
};
struct DeviceQueue {
    std::string name, register_block, packet;
    std::uint64_t depth{};
};
struct DeviceDescription {
    std::string id, bus, coherence, firmware, power, reset;
    std::uint64_t dma_alignment{}, dma_max_bytes{};
    bool events{}, interrupts{};
    std::vector<RegisterBlock> registers;
    std::vector<CommandPacket> packets;
    std::vector<DeviceQueue> queues;
};
DeviceDescription parse_device_description(std::string_view);
std::string describe_device(const DeviceDescription&);
void validate_device_description(const DeviceDescription&);
struct Node {
    std::string name;
    Type type{AC_U32}; Op op{AC_INPUT};
    std::size_t count{}, left{}, right{};
};
struct Program {
    std::vector<Node> nodes;
    std::vector<std::size_t> outputs;
    void validate() const;
    std::string dot() const;
};
Program parse_program(std::string_view source);
Resource parse_resource(std::string_view source);
std::string describe_resource(const Resource&);
void validate_resource(const Resource&);
bool valid_operation(Type,Op) noexcept;
bool supports(const Resource&,Type,Op) noexcept;
std::size_t capacity(const Resource&,Op) noexcept;
std::string op_name(Op);
std::string type_name(Type);
using Execute=std::function<void(Type,Op,std::span<const Word>,std::span<const Word>,std::span<Word>)>;
struct Provider { Resource resource; Execute execute; };
Provider scalar_cpu();
Provider simd_cpu();
Provider parallel_cpu(unsigned threads=0);
Provider virtual_device(Resource);
Provider kernel_device(Resource,const std::string& path);
std::vector<Provider> opencl_devices();
bool opencl_available() noexcept;
std::vector<Provider> vulkan_devices();
bool vulkan_available() noexcept; // build support, not device presence
std::vector<Provider> cuda_devices();
bool cuda_available() noexcept; // build support, not driver or device presence
std::vector<Resource> inventory(); // Linux PCI/USB discovery only, not executable claims
struct PlacementCandidate {std::string resource;std::size_t count;std::uint64_t score;};
using PlacementHook=std::function<std::size_t(std::size_t node,std::size_t offset,Type,Op,std::span<const PlacementCandidate>)>;
bool extens1bl_available() noexcept;
PlacementHook script_policy(unsigned language,std::string source);
struct Options {
    std::size_t tile_words=65536, max_live_bytes=256u<<20;
    bool parallel=true,use_profiles=true,integer_proofs=false,synth_selection=false;
    std::string only_resource;
    PlacementHook choose;
};
struct Tile {
    std::size_t node{}, offset{}, count{};
    std::string resource; double estimated_ns{};
    std::string proof;
    std::vector<std::pair<std::string,std::uint64_t>> candidate_scores;
    std::string selection_proof;
};
struct Plan { std::vector<Tile> tiles; };
struct Sample {
    std::size_t node{},offset{},count{};
    std::string resource; std::uint64_t elapsed_ns{};
};
using Bindings=std::map<std::string,Words>;
struct Value { Type type; Words words; };
struct Result {
    std::map<std::string,Value> outputs;
    std::vector<Sample> samples;
};
struct Profile {
    std::uint64_t words{}, elapsed_ns{}, calls{};
};
// High-water marks for requested Word storage. The total is measured while
// values and reduction staging coexist; it can be less than the sum of peaks.
struct HostMemoryUsageV2 {
    std::size_t peak_value_bytes{}, peak_staging_bytes{}, peak_total_bytes{};
};
class DagJobV3;
class Engine {
    std::vector<Provider> providers_;
    std::map<std::string,Profile> profiles_;
public:
    Engine()=default;
    Engine(const Engine&)=delete;
    Engine& operator=(const Engine&)=delete;
    void add(Provider);
    void add_many(std::vector<Provider>);
    const Resource& resource(std::size_t n) const {return providers_.at(n).resource;}
    std::size_t resource_count() const noexcept {return providers_.size();}
    std::vector<Resource> resources() const;
    Plan plan(const Program&,const Options& = {}) const;
    void verify(const Program&,const Plan&,const Options& = {}) const;
    Result run(const Program&,const Plan&,const Bindings&,const Options& = {});
    const auto& profiles() const noexcept {return profiles_;}
    void save_profiles(const std::string& directory) const;
    void load_profiles(const std::string& directory);
    // Execute in program order and release each non-output value after its last
    // consumer completes. The budget counts engine-owned Word payloads (including
    // input copies, outputs and per-node reduction scratch), not caller bindings,
    // provider allocations, allocator overhead or execution metadata.
    // Uses the standard placement rules and rejects plans over budget.
    Plan plan_memory_v2(const Program&,const Options& = {}) const;
    HostMemoryUsageV2 verify_memory_v2(const Program&,const Plan&,const Options& = {}) const;
    Result run_memory_v2(const Program&,const Plan&,const Bindings&,const Options& = {});
    // See <archcompute/dag.hpp>. LibEvt owns worker threads and the caller
    // pumps the loop. The job owns the submitted graph, plan and bindings.
    DagJobV3 submit_dag_v3(evt_loop*, Program, Plan, Bindings, const Options& = {}) const;
private:
    Plan plan_impl(const Program&,const Options&,bool live_memory) const;
    HostMemoryUsageV2 verify_impl(const Program&,const Plan&,const Options&,
                                 std::vector<std::size_t>* last_uses) const;
    Result run_impl(const Program&,const Plan&,const Bindings&,const Options&,bool live_memory);
};
struct SynthChoice {std::uint64_t minimum{};std::string proof;};
SynthChoice synthesize_minimum(std::span<const std::uint64_t> scores);
bool verify_minimum(std::span<const std::uint64_t> scores,const SynthChoice&);
// Opt-in list scheduling: place longer remaining dependency paths first, with
// projected execution-domain queues and operand transfer costs. Estimates
// include tile work and modeled transfers, without queue wait. The returned v1
// plan executes in node order; the projected queues describe placement only.
Plan plan_critical_path(const Engine&,const Program&,const Options& = {});
std::string certify_tile(std::size_t offset,std::size_t count,std::size_t total,std::size_t cap);
bool verify_tile(std::size_t offset,std::size_t count,std::size_t total,std::size_t cap,std::string_view proof);
std::string certify_dag_constraints(const Program&,const Plan&,std::size_t max_live_bytes);
bool verify_dag_constraints(const Program&,const Plan&,std::size_t max_live_bytes,std::string_view proof);
// POSIX IPCtk transport; caller explicitly supplies a connected two-way channel.
// The provider takes duplicate descriptors and closes them on last use.
Provider ipc_provider(Resource, int read_fd, int write_fd, int timeout_ms=30000);
void ipc_serve(int read_fd,int write_fd,Provider, std::size_t max_requests=1024,int timeout_ms=30000);
bool ipc_available() noexcept;
} // namespace archcompute
