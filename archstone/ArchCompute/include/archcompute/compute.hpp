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
};
struct SynthChoice {std::uint64_t minimum{};std::string proof;};
SynthChoice synthesize_minimum(std::span<const std::uint64_t> scores);
bool verify_minimum(std::span<const std::uint64_t> scores,const SynthChoice&);
std::string certify_tile(std::size_t offset,std::size_t count,std::size_t total,std::size_t cap);
bool verify_tile(std::size_t offset,std::size_t count,std::size_t total,std::size_t cap,std::string_view proof);
// POSIX IPCtk transport; caller explicitly supplies a connected two-way channel.
// The provider takes duplicate descriptors and closes them on last use.
Provider ipc_provider(Resource, int read_fd, int write_fd, int timeout_ms=30000);
void ipc_serve(int read_fd,int write_fd,Provider, std::size_t max_requests=1024,int timeout_ms=30000);
bool ipc_available() noexcept;
} // namespace archcompute
