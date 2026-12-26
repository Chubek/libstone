#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <utility>

namespace capsule {
using Bytes = std::string; // byte-preserving, not necessarily UTF-8
using Digest = std::string; // canonical lower-case SHA-256 hex
struct Error : std::runtime_error { using std::runtime_error::runtime_error; };
inline constexpr std::size_t max_blob = 64u << 20, max_manifest = 4u << 20, max_bundle = 256u << 20;
Digest hash(std::string_view bytes);
bool valid_digest(std::string_view);
Bytes read_file(const std::filesystem::path&, std::size_t limit=max_blob);
void write_file(const std::filesystem::path&, std::string_view); // exclusive, never overwrites

// Store root must be selected by the local host, not by a capsule.
class Store {
    int dir_=-1;
public:
    explicit Store(const std::filesystem::path&);
    ~Store(); Store(const Store&)=delete; Store& operator=(const Store&)=delete;
    Digest put(std::string_view);
    Bytes get(const Digest&) const; // verifies hash on every read
};

enum class Category : std::uint8_t { Semantic, Observation, Assumption, Cache };
enum class Reproducibility : std::uint8_t { Bytes, Semantic };
enum class Verdict : std::uint8_t { Unknown, Tested, Bounded, Proven, Refuted };
enum class Decision : std::uint8_t { Accepted, Fallback, Error };
struct Input {
    Category category=Category::Semantic;
    Digest content;
    std::uint64_t epoch=0; // required for observations; zero otherwise
    Digest target; // required for observations; empty otherwise
    bool operator==(const Input&) const=default;
};
struct Environment {
    bool pinned=false;
    std::string value; // empty if excluded; excluded values cannot be requested
    bool operator==(const Environment&) const=default;
};
struct Component {
    std::string name, version;
    Digest implementation; // artifact hash attested by local host registration
    bool operator==(const Component&) const=default;
};
struct Budget {
    std::uint64_t steps=1000000, bytes=max_blob;
    bool operator==(const Budget&) const=default;
};
struct Stage {
    Component pass, validator;
    std::vector<std::string> reads, environment; // sorted, unique declared capabilities
    Budget budget;
    std::string guard; // name of assumption whose bytes must be evaluated by registered guard
    std::optional<Component> guard_checker;
    bool operator==(const Stage&) const=default;
};
struct Recipe {
    Digest source, ir, target, toolchain, semantics;
    std::uint64_t revision=0, seed=0;
    Reproducibility reproducibility=Reproducibility::Bytes;
    std::map<std::string,Input> inputs;
    std::map<std::string,Environment> environment;
    std::vector<Stage> stages;
    bool allow_bounded=false; // opt-in; never equated with universal proof
    bool operator==(const Recipe&) const=default;
};
struct Evidence {
    Verdict verdict=Verdict::Unknown;
    std::string scope; // actual semantic model / method / finite domain
    std::uint64_t checked=0;
    Digest artifact; // proof/observations/counterexample, never a naked success flag
    bool operator==(const Evidence&) const=default;
};
struct Step {
    Digest before, candidate, selected;
    Decision decision=Decision::Error;
    Evidence evidence;
    std::string reason;
    std::vector<std::string> inputs, environment; // actually observed, sorted
    bool operator==(const Step&) const=default;
};
struct Manifest {
    Recipe recipe;
    Digest output;
    std::vector<Step> steps;
    bool operator==(const Manifest&) const=default;
};
Bytes encode(const Recipe&);
Bytes encode(const Manifest&);
Recipe decode_recipe(std::string_view);
Manifest decode_manifest(std::string_view);
Digest recipe_id(const Recipe&);
Digest pipeline_id(const Recipe&);
Digest evidence_id(const Manifest&);
std::vector<Digest> references(const Manifest&); // complete sorted transitive blob closure (flat schema)
Digest save(Store&,const Manifest&);
Manifest load(const Store&,const Digest&);
void verify(const Store&,const Manifest&); // integrity and structural consistency, NOT proof validity
Bytes pack(const Store&,const Digest&); // self-contained bounded capsule exchange
Digest unpack(Store&,std::string_view); // checks all bytes before publishing manifest
std::string inspect(const Manifest&);
std::string diff(const Manifest&,const Manifest&);

// Native callbacks are trusted code. Context restricts all broker-mediated
// reads, supplies pinned values, and meters declared work. It is not an OS sandbox.
class Context {
    const Store& store_; const Recipe& recipe_; const Stage& stage_;
    std::uint64_t steps_=0, bytes_=0, rng_=0;
    bool failed_=false;
    std::vector<std::string> read_, env_;
public:
    Context(const Store&,const Recipe&,const Stage&,std::size_t stage_index);
    void tick(std::uint64_t n=1);
    void account(std::uint64_t n);
    bool healthy() const noexcept { return !failed_; }
    Bytes input(std::string_view name);
    std::string environment(std::string_view name);
    // The target and semantic model are always declared and content-addressed.
    Bytes target(); Bytes semantics();
    std::uint64_t random(); // deterministic SplitMix64 from recipe seed
    std::vector<std::string> reads() const; std::vector<std::string> environments() const;
};
struct Validation { Verdict verdict=Verdict::Unknown; std::string scope; std::uint64_t checked=0; Bytes evidence; };
using Pass = std::function<Bytes(Context&,std::string_view)>;
using Validator = std::function<Validation(Context&,std::string_view,std::string_view)>;
using Guard = std::function<bool(Context&,std::string_view)>;
class Registry {
    Digest toolchain_;
    template<class F> using Entry=std::pair<Component,F>;
    std::map<std::string,Entry<Pass>> passes_;
    std::map<std::string,Entry<Validator>> validators_;
    std::map<std::string,Entry<Guard>> guards_;
    std::function<void(const Store&,const Recipe&)> recipe_checker_;
public:
    explicit Registry(Digest toolchain);
    const Digest& toolchain() const { return toolchain_; }
    void add_pass(Component,Pass); void add_validator(Component,Validator); void add_guard(Component,Guard);
    void set_recipe_checker(std::function<void(const Store&,const Recipe&)> check) { recipe_checker_=std::move(check); }
    void check_recipe(const Store& s,const Recipe& r) const { if(recipe_checker_)recipe_checker_(s,r); }
    const Pass& pass(const Component&) const; const Validator& validator(const Component&) const; const Guard& guard(const Component&) const;
};
struct Measurement { std::size_t stage; std::uint64_t elapsed_ns, input_bytes, candidate_bytes; };
struct Execution { Manifest manifest; std::vector<Measurement> measurements; }; // outside canonical manifest
Execution run(Store&,const Registry&,const Recipe&);
struct Replay { bool matched=false, exact=false; Digest replayed; std::string reason; };
Replay replay(Store&,const Registry&,const Digest&);
// Hosts must update the gate on every semantic revision; stale results cannot publish.
class RevisionGate {
    mutable std::mutex mu_; std::uint64_t revision_; std::optional<Digest> expected_, published_;
public:
    explicit RevisionGate(std::uint64_t r=0):revision_(r){}
    explicit RevisionGate(const Recipe& r):revision_(r.revision),expected_(recipe_id(r)){}
    void advance(std::uint64_t); void advance(const Recipe&);
    bool publish(const Manifest&);
    std::optional<Digest> current() const;
};
// Cache keys include every declared input (conservative invalidation). A hit
// verifies the bundle but does not confer trust; replay before accepting remote work.
class Cache {
    mutable std::mutex mu_; std::map<Digest,Digest> entries_;
public:
    void remember(Store&,const Digest&);
    std::optional<Digest> find(const Store&,const Recipe&) const;
};
}
