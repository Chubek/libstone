#pragma once
#include <shiba30.h>
#include <shiba30_semantic.h>
#include <libsema/ConversionCheck.hpp>
#include <libsema/SymbolTable.hpp>
#include <libtype/TypeUniverse.hpp>
#include <libtype/Unification.hpp>
#include <cstdint>
#include <Weighstone/CCINT/IntegerSemantics.hpp>
#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The generic database is a provider SDK, not a second language standard.
// Profile authors define their own constructors, conversions, effects and
// ownership rules. Only explicit obligations and registered stages can
// justify a CHECKED status.
namespace shiba30::semantics {
namespace fs = firestone;
namespace cc = weighstone::ccint;
using type_id = std::size_t;
using symbol_id = std::size_t;
using scope_id = fs::sema::ScopeId;
using obligation_id = std::size_t;
inline constexpr std::size_t none = fs::ir::invalid_id;

enum class verdict { satisfied, violated, unknown };
struct evidence {
    verdict result = verdict::unknown;
    std::string explanation;
};
enum class ownership { unknown, value, owned, shared, borrowed, moved };

struct limits {
    std::size_t nodes = 200000, types = 4096, symbols = 100000, scopes = 100000;
    std::size_t obligations = 100000, constructors = 1024, conversions = 65536;
    std::size_t overloads_per_name = 1024, visible_per_node = 256;
    std::size_t max_stage_count = 128, visible_total = 1000000;
};

struct ast_node {
    std::string kind, text;
    std::size_t begin, end;
    std::vector<sh_id> children;
};

// Constructor identity, arguments, and attributes are language-semantic
// information. A LibType projection, when present, is only a structural
// representation. Signless projections never erase distinct nominal types.
struct type_descriptor {
    std::string constructor, spelling;
    std::vector<type_id> arguments;
    std::map<std::string,std::string> attributes;
    std::optional<fs::type::Type> structural;
    std::optional<cc::IntegerSemantics> integer;
    // The profile explicitly opts in to LibSema scalar conversion policy for
    // this type. Distinct descriptors with equal scalar projections do not
    // become implicitly convertible by virtue of that projection.
    bool scalar_conversions = false;
    friend bool operator==(const type_descriptor&, const type_descriptor&) = default;
};
struct type_constructor {
    std::string name;
    std::size_t minimum_arguments = 0, maximum_arguments = 0;
    std::function<void(const type_descriptor&)> validate;
};
struct type_record {
    type_descriptor descriptor;
    std::optional<fs::type::TypeId> structural_id;
};

struct callable {
    std::vector<type_id> parameters;
    bool variadic = false;
    friend bool operator==(const callable&, const callable&) = default;
};
struct symbol_descriptor {
    std::string name_space, name;
    type_id type = none;
    sh_id declaration = SH_NONE;
    bool mutable_value = false;
    std::optional<callable> signature;
    std::set<std::string> effects;
    ownership lifetime = ownership::unknown;
};
struct symbol_record {
    scope_id scope;
    symbol_descriptor descriptor;
};
enum class overload_status { no_match, unique, ambiguous };
struct overload_result {
    overload_status status = overload_status::no_match;
    std::optional<symbol_id> selected;
    std::vector<symbol_id> best;
};
struct shape_unification {
    evidence conclusion;
    std::optional<fs::type::TypeSubstitution> substitution;
};

struct obligation {
    sh_id origin;
    std::string code, message;
    evidence proof;
    bool resolved = false;
};
struct stage_report {
    std::string name;
    evidence conclusion;
};

class database {
    std::map<sh_id, ast_node> ast_;
    sh_id root_;
    std::uint64_t revision_;
    limits limits_;
    fs::type::TypeUniverse universe_;
    std::map<std::string, type_constructor, std::less<>> constructors_;
    std::vector<type_record> types_;
    // LibSema resolves lexical scope and hiding. Its entry points identify
    // an overload group; the group's richer semantic records live here.
    fs::sema::SymbolTable names_;
    std::size_t scope_count_ = 1;
    struct group { scope_id scope; std::vector<symbol_id> symbols; };
    std::vector<group> groups_;
    std::vector<symbol_record> symbols_;
    struct conversion_rule { unsigned cost; bool explicit_only; };
    std::map<std::pair<type_id,type_id>,conversion_rule> conversions_;
    std::map<sh_id, type_id> typing_;
    std::map<sh_id, symbol_id> binding_;
    std::map<sh_id, scope_id> node_scopes_;
    std::map<sh_id, std::set<std::string>> visible_;
    std::map<sh_id, std::set<std::string>> effects_;
    std::map<sh_id, ownership> ownership_;
    std::vector<obligation> obligations_;
    std::vector<stage_report> stages_;
    bool truncated_visibility_ = false;
    std::size_t visible_count_ = 0;
    const sh_context* original_context_;
    static void check(bool valid, const char* message) {
        if (!valid) throw std::invalid_argument(message);
    }
    static void room(std::size_t size, std::size_t cap, const char* message) {
        if (size >= cap) throw std::length_error(message);
    }
    static void text(std::string_view value, bool empty = false) {
        check((empty || !value.empty()) && value.size() <= 65536 &&
              value.find('\0') == value.npos, "invalid semantic text");
    }
    static std::string key(std::string_view ns, std::string_view name) {
        text(ns, true); text(name);
        return std::to_string(ns.size()) + ":" + std::string(ns) + std::string(name);
    }
    void require_node(sh_id node) const {
        check(ast_.contains(node), "semantic fact refers to an unreachable AST node");
    }
    static void valid_evidence(const evidence& proof) {
        check(proof.result == verdict::satisfied || proof.result == verdict::violated ||
              proof.result == verdict::unknown, "invalid semantic verdict");
        text(proof.explanation);
    }
    void valid_type(type_id id) const { check(id < types_.size(), "unknown semantic type"); }
    void valid_scope(scope_id id) const { check(id < scope_count_, "unknown lexical scope"); }
    static void structural_limits(const fs::type::Type& type) {
        std::vector<std::pair<const fs::type::Type*,unsigned>> work{{&type,1}};
        std::size_t count=0;
        while(!work.empty()){
            auto [node,depth]=work.back();work.pop_back();
            check(++count<=4096 && depth<=64,"semantic structural type limit");
            check(node->parts.size()<=4096-count && work.size()<=4096-count-node->parts.size(),
                  "semantic structural type limit");
            for(const auto& part:node->parts) work.emplace_back(&part,depth+1);
        }
    }
    static std::optional<fs::ir::Type> scalar(const type_descriptor& t) {
        if (!t.scalar_conversions || !t.structural || t.structural->kind != fs::type::Kind::Atomic)
            return {};
        return t.structural->scalar;
    }

  public:
    explicit database(const sh_context* ctx, limits caps = {})
        : root_(ctx ? sh_root(ctx,SH_AST) : SH_NONE),
          revision_(ctx ? sh_semantic_revision(ctx) : 0), limits_(caps), original_context_(ctx) {
        check(ctx && root_ != SH_NONE, "semantic DB requires a rooted AST");
        check(caps.nodes && caps.types && caps.symbols && caps.scopes && caps.obligations &&
              caps.constructors && caps.conversions && caps.overloads_per_name && caps.visible_per_node &&
              caps.max_stage_count && caps.visible_total, "semantic limits must be positive");
        std::size_t source_size = 0;
        sh_source(ctx, &source_size);
        std::vector<sh_id> pending{root_};
        while (!pending.empty()) {
            auto id = pending.back();
            pending.pop_back();
            room(ast_.size(), caps.nodes, "semantic AST node limit");
            check(!ast_.contains(id), "semantic AST cannot be shared or cyclic");
            sh_node node{};
            check(sh_get(ctx, SH_AST, id, &node) && node.kind && node.text &&
                  node.begin <= node.end && node.end <= source_size &&
                  (!node.count || node.children), "malformed semantic AST node");
            check(node.count <= caps.nodes - ast_.size() &&
                  pending.size() <= caps.nodes - ast_.size() - node.count,
                  "semantic AST child limit");
            ast_node owned{node.kind,node.text,node.begin,node.end,{}};
            if (node.count) {
                owned.children.assign(node.children, node.children + node.count);
                pending.insert(pending.end(), owned.children.rbegin(),owned.children.rend());
            }
            ast_.emplace(id,std::move(owned));
        }
    }

    sh_id root() const noexcept { return root_; }
    std::uint64_t revision() const noexcept { return revision_; }
    const auto& nodes() const noexcept { return ast_; }
    const ast_node& node(sh_id id) const { return ast_.at(id); }
    const auto& type_universe() const noexcept { return universe_; }
    const type_record& type(type_id id) const { return types_.at(id); }
    const symbol_record& symbol(symbol_id id) const { return symbols_.at(id); }
    const auto& obligations() const noexcept { return obligations_; }
    const auto& stages() const noexcept { return stages_; }

    void register_constructor(type_constructor schema) {
        text(schema.name);
        check(schema.minimum_arguments <= schema.maximum_arguments &&
              schema.maximum_arguments <= 1024, "invalid semantic constructor arity");
        room(constructors_.size(), limits_.constructors, "semantic constructor limit");
        auto name = schema.name;
        check(constructors_.emplace(std::move(name),std::move(schema)).second,
              "duplicate semantic constructor");
    }
    type_id intern(type_descriptor descriptor) {
        text(descriptor.constructor); text(descriptor.spelling);
        auto schema = constructors_.find(descriptor.constructor);
        check(schema != constructors_.end(), "unregistered semantic type constructor");
        check(descriptor.arguments.size() >= schema->second.minimum_arguments &&
              descriptor.arguments.size() <= schema->second.maximum_arguments,
              "wrong semantic constructor arity");
        for (auto arg : descriptor.arguments) valid_type(arg);
        check(descriptor.attributes.size() <= 128, "semantic type attribute limit");
        for (const auto& [name,value] : descriptor.attributes) { text(name); text(value,true); }
        if (descriptor.integer) {
            check(descriptor.integer->width && descriptor.integer->width <= 4096,
                  "semantic integer width limit");
            check(descriptor.integer->signedness==cc::Signedness::signed_integer ||
                  descriptor.integer->signedness==cc::Signedness::unsigned_integer,
                  "invalid semantic integer signedness");
            check(descriptor.integer->overflow>=cc::OverflowMode::wrapping &&
                  descriptor.integer->overflow<=cc::OverflowMode::poison &&
                  descriptor.integer->exceptional>=cc::ExceptionalMode::trapping &&
                  descriptor.integer->exceptional<=cc::ExceptionalMode::poison &&
                  descriptor.integer->shifts>=cc::ShiftMode::invalid &&
                  descriptor.integer->shifts<=cc::ShiftMode::modulo_width,
                  "invalid semantic integer policies");
            if (descriptor.structural) {
                check(descriptor.structural->kind == fs::type::Kind::Atomic &&
                      descriptor.structural->scalar.kind == fs::ir::TypeKind::Integer &&
                      descriptor.structural->scalar.bits == descriptor.integer->width,
                      "integer policy disagrees with structural type");
            }
        }
        if (descriptor.scalar_conversions)
            check(scalar(descriptor).has_value(), "scalar conversion policy requires atomic representation");
        if (descriptor.structural) {
            structural_limits(*descriptor.structural);
            fs::type::validate(*descriptor.structural,true);
        }
        if (schema->second.validate) schema->second.validate(descriptor);
        for (type_id i = 0; i < types_.size(); ++i)
            if (types_[i].descriptor == descriptor) return i;
        room(types_.size(),limits_.types,"semantic type limit");
        std::optional<fs::type::TypeId> shape;
        if (descriptor.structural) shape = universe_.intern(*descriptor.structural);
        types_.push_back({std::move(descriptor),shape});
        return types_.size()-1;
    }

    scope_id root_scope() const noexcept { return names_.root(); }
    scope_id new_scope(scope_id parent) {
        valid_scope(parent);
        room(scope_count_, limits_.scopes,"semantic scope limit");
        auto id = names_.child(parent);
        ++scope_count_;
        return id;
    }
    symbol_id declare(scope_id scope, symbol_descriptor descriptor) {
        valid_scope(scope); valid_type(descriptor.type); require_node(descriptor.declaration);
        if (descriptor.signature) {
            check(descriptor.signature->parameters.size() <= 1024, "callable parameter limit");
            for (auto type : descriptor.signature->parameters) valid_type(type);
        }
        for (const auto& effect : descriptor.effects) text(effect);
        room(symbols_.size(),limits_.symbols,"semantic symbol limit");
        auto index = key(descriptor.name_space,descriptor.name);
        auto local = names_.lookup_local(scope,index);
        std::size_t group_id;
        if (local) {
            group_id = local->declaration;
            auto& g = groups_.at(group_id);
            room(g.symbols.size(),limits_.overloads_per_name,"semantic overload limit");
            check(descriptor.signature.has_value(),"duplicate non-callable symbol");
            for (auto id : g.symbols) {
                const auto& other = symbols_.at(id).descriptor;
                check(other.signature.has_value(),"callable conflicts with ordinary symbol");
                check(other.signature != descriptor.signature,"duplicate overload signature");
                check(other.declaration != descriptor.declaration,"duplicate overload declaration");
            }
        } else {
            // The LibSema entry is an index, not the symbol's representation.
            group_id = groups_.size();
            groups_.push_back({scope,{}});
            names_.declare(scope, {index, fs::ir::Type::pointer("shiba.semantic.group"), false, group_id});
        }
        auto id = symbols_.size();
        symbols_.push_back({scope,std::move(descriptor)});
        groups_.at(group_id).symbols.push_back(id);
        return id;
    }

    std::vector<symbol_id> lookup(scope_id scope,std::string_view name_space,std::string_view name) const {
        valid_scope(scope);
        if (auto* entry = names_.lookup(scope,key(name_space,name)))
            return groups_.at(entry->declaration).symbols;
        return {};
    }
    void set_scope(sh_id node,scope_id scope) {
        require_node(node); valid_scope(scope);
        auto [it,inserted]=node_scopes_.emplace(node,scope);
        check(inserted || it->second==scope,"conflicting semantic scope facts");
    }
    std::optional<scope_id> scope_of(sh_id node) const {
        require_node(node); auto it=node_scopes_.find(node);
        return it==node_scopes_.end()?std::optional<scope_id>{}:it->second;
    }
    void assign_type(sh_id node,type_id id) {
        require_node(node); valid_type(id);
        auto [it,inserted]=typing_.emplace(node,id);
        check(inserted || it->second==id,"conflicting semantic type facts");
    }
    std::optional<type_id> type_of(sh_id node) const {
        require_node(node); auto it=typing_.find(node);
        return it==typing_.end()?std::optional<type_id>{}:it->second;
    }
    void bind(sh_id reference,symbol_id id) {
        require_node(reference); (void)symbols_.at(id);
        auto [it,inserted]=binding_.emplace(reference,id);
        check(inserted || it->second==id,"conflicting semantic binding");
    }
    std::optional<symbol_id> binding(sh_id reference) const {
        require_node(reference); auto it=binding_.find(reference);
        return it==binding_.end()?std::optional<symbol_id>{}:it->second;
    }
    void expose_visible(sh_id node,scope_id scope,std::string_view name_space) {
        require_node(node); valid_scope(scope); text(name_space,true);
        auto& visible = visible_[node];
        for (const auto& entry : names_.visible(scope)) {
            const auto& group = groups_.at(entry.declaration);
            const auto& descriptor = symbols_.at(group.symbols.front()).descriptor;
            if (descriptor.name_space != name_space || visible.contains(descriptor.name)) continue;
            if (visible.size() == limits_.visible_per_node || visible_count_ == limits_.visible_total) {
                truncated_visibility_=true; break;
            }
            visible.insert(descriptor.name); ++visible_count_;
        }
    }

    // Conversions are directional, direct, and ranked by profile policy;
    // no transitive closure is presumed (chaining can change language meaning).
    void add_conversion(type_id from,type_id to,unsigned cost = 1,bool explicit_only = false) {
        valid_type(from); valid_type(to);
        check(from != to && cost && cost < 1000000, "invalid semantic conversion cost");
        room(conversions_.size(),limits_.conversions,"semantic conversion limit");
        check(conversions_.emplace(std::pair{from,to},conversion_rule{cost,explicit_only}).second,
              "duplicate semantic conversion");
    }
    std::optional<unsigned> conversion(type_id from,type_id to,bool explicit_conversion=false) const {
        valid_type(from); valid_type(to);
        if (from==to) return 0u;
        if (auto it=conversions_.find({from,to}); it!=conversions_.end()) {
            if (it->second.explicit_only && !explicit_conversion) return {};
            return it->second.cost;
        }
        const auto& a=type(from).descriptor;
        const auto& b=type(to).descriptor;
        auto sa=scalar(a), sb=scalar(b);
        if (!sa || !sb || *sa==*sb) return {}; // distinct nominal identities
        if (bool(a.integer)!=bool(b.integer) ||
            (a.integer && a.integer->signedness!=b.integer->signedness)) return {};
        auto rank=fs::sema::classify_conversion(*sa,*sb);
        if (!fs::sema::conversion_allowed(rank,explicit_conversion)) return {};
        return rank==fs::sema::ConversionRank::Widening?1u:2u;
    }
    // A structural equation is explicitly separate from the language's
    // nominal type equality. Return the actual LibType substitution; the
    // profile decides whether a structural solution is sufficient evidence.
    shape_unification unify_shapes(type_id lhs,type_id rhs) const {
        valid_type(lhs); valid_type(rhs);
        const auto& a=type(lhs).descriptor.structural;
        const auto& b=type(rhs).descriptor.structural;
        if(!a || !b) return {{verdict::unknown,"type has no structural projection"},{}};
        auto solution=fs::type::unify(*a,*b);
        if(!solution) return {{verdict::violated,"LibType structural equation has no solution"},{}};
        return {{verdict::satisfied,"LibType structural equation solved"},std::move(solution)};
    }
    overload_result resolve_overload(scope_id scope,std::string_view name_space,std::string_view name,
                                     const std::vector<type_id>& arguments) const {
        check(arguments.size()<=1024,"overload argument limit");
        for (auto type:arguments) valid_type(type);
        struct match { symbol_id id; std::vector<unsigned> costs; bool variadic; };
        std::vector<match> matches;
        for (auto id : lookup(scope,name_space,name)) {
            const auto& sig=symbol(id).descriptor.signature;
            if (!sig || arguments.size()<sig->parameters.size() ||
                (!sig->variadic && arguments.size()!=sig->parameters.size())) continue;
            match m{id,{},sig->variadic};
            bool valid=true;
            for (std::size_t i=0;i<arguments.size();++i) {
                if (i>=sig->parameters.size()) m.costs.push_back(1000000);
                else if (auto cost=conversion(arguments[i],sig->parameters[i])) m.costs.push_back(*cost);
                else { valid=false; break; }
            }
            if (valid) matches.push_back(std::move(m));
        }
        auto better=[](const match& a,const match& b) {
            bool strict=false;
            for (std::size_t i=0;i<a.costs.size();++i) {
                if (a.costs[i]>b.costs[i]) return false;
                strict |= a.costs[i]<b.costs[i];
            }
            return strict || (!a.variadic && b.variadic);
        };
        overload_result out;
        for (const auto& m : matches) {
            if (std::none_of(matches.begin(),matches.end(),[&](const auto& n){
                return n.id!=m.id && better(n,m);
            })) out.best.push_back(m.id);
        }
        if (out.best.size()==1) { out.status=overload_status::unique; out.selected=out.best[0]; }
        else if (!out.best.empty()) out.status=overload_status::ambiguous;
        return out;
    }

    void assign_effects(sh_id node,std::set<std::string> effects) {
        require_node(node); check(effects.size()<=1024,"semantic effect limit");
        for (const auto& effect : effects) text(effect);
        auto it=effects_.find(node);
        check(it==effects_.end() || it->second==effects,"conflicting effect facts");
        effects_.insert_or_assign(node,std::move(effects));
    }
    std::optional<std::set<std::string>> effects_of(sh_id node) const {
        require_node(node);
        if (auto it=effects_.find(node);it!=effects_.end()) return it->second;
        return {};
    }
    void assign_ownership(sh_id node,ownership value) {
        require_node(node);
        check(value>=ownership::unknown && value<=ownership::moved,"invalid ownership status");
        auto [it,inserted]=ownership_.emplace(node,value);
        check(inserted || it->second==value,"conflicting ownership facts");
    }
    ownership ownership_of(sh_id node) const {
        require_node(node); auto it=ownership_.find(node);
        return it==ownership_.end()?ownership::unknown:it->second;
    }

    obligation_id require(sh_id origin,std::string code,std::string message) {
        if (origin!=SH_NONE) require_node(origin);
        text(code); text(message);
        room(obligations_.size(),limits_.obligations,"semantic obligation limit");
        obligations_.push_back({origin,std::move(code),std::move(message),{},false});
        return obligations_.size()-1;
    }
    void discharge(obligation_id id,evidence proof) {
        valid_evidence(proof);
        auto& obligation=obligations_.at(id);
        check(!obligation.resolved,"obligation was already resolved");
        obligation.proof=std::move(proof); obligation.resolved=true;
    }
    evidence conversion_evidence(type_id from,type_id to,bool explicit_conversion=false) const {
        if (conversion(from,to,explicit_conversion)) return {verdict::satisfied,"registered or permitted scalar conversion"};
        return {verdict::violated,"no conversion under selected semantic conversion policy"};
    }
    evidence effect_evidence(sh_id node,const std::set<std::string>& allowed) const {
        auto actual=effects_of(node);
        if (!actual) return {verdict::unknown,"effects not published"};
        if (std::includes(allowed.begin(),allowed.end(),actual->begin(),actual->end()))
            return {verdict::satisfied,"all explicit effects are permitted"};
        return {verdict::violated,"effect set exceeds declared capability"};
    }
    evidence ownership_evidence(sh_id node,const std::set<ownership>& allowed) const {
        auto actual=ownership_of(node);
        if (actual==ownership::unknown) return {verdict::unknown,"ownership not established"};
        if (allowed.contains(actual)) return {verdict::satisfied,"ownership state permitted by rule"};
        return {verdict::violated,"ownership state forbidden by rule"};
    }

    cc::IntegerResult evaluate_integer(type_id id,cc::IntOp op,const cc::BigInt& a,
                                       const std::optional<cc::BigInt>& b={}) const {
        const auto& policy=type(id).descriptor.integer;
        if (!policy) return {}; // no integer semantics supplied for this type
        // Never silently truncate a literal before the checked operation.
        check(policy->fits(a) && (!b || policy->fits(*b)),"integer operand outside declared domain");
        if (b && (op==cc::IntOp::shl || op==cc::IntOp::lshr || op==cc::IntOp::ashr))
            return cc::integer_shift(*policy,op,cc::BitVector(policy->width,a),*b);
        std::optional<cc::BitVector> rhs;
        if (b) rhs.emplace(policy->width,*b);
        return cc::evaluate_integer(*policy,op,cc::BitVector(policy->width,a),rhs);
    }
    static evidence integer_evidence(const cc::IntegerResult& result) {
        if (result.defined()) return {verdict::satisfied,"Weighstone integer operation is defined under selected model"};
        if (result.status==cc::IntStatus::unknown) return {verdict::unknown,"integer model unavailable"};
        return {verdict::violated,"Weighstone integer operation is exceptional under selected model"};
    }

    void record_stage(std::string name,evidence result) {
        text(name); valid_evidence(result);
        room(stages_.size(),limits_.max_stage_count,"semantic stage limit");
        check(std::none_of(stages_.begin(),stages_.end(),[&](const auto& s){return s.name==name;}),
              "duplicate semantic stage result");
        stages_.push_back({std::move(name),std::move(result)});
    }
    sh_semantic_state status() const {
        bool incomplete = stages_.empty() || truncated_visibility_;
        for (const auto& s : stages_) {
            if (s.conclusion.result==verdict::violated) return SH_SEMANTIC_INVALID;
            incomplete |= s.conclusion.result==verdict::unknown;
        }
        for (const auto& o : obligations_) {
            if (o.resolved && o.proof.result==verdict::violated) return SH_SEMANTIC_INVALID;
            incomplete |= !o.resolved || o.proof.result==verdict::unknown;
        }
        return incomplete?SH_SEMANTIC_INCOMPLETE:SH_SEMANTIC_CHECKED;
    }
    // Project the richer DB to the existing C ABI. Full semantic facts and
    // proof/evidence remain in the provider's immutable retained DB. No IR
    // shape is advertised as the language's type identity.
    void publish(sh_context* ctx) const {
        check(ctx==original_context_ && sh_semantic_revision(ctx)==revision_,
              "semantic DB belongs to a different or stale translation");
        for (const auto& [node,id]:typing_) {
            const auto& t=type(id).descriptor;
            sh_semantic_type projection{t.spelling.c_str(),0,0,0,0,0};
            if (t.integer) projection.is_unsigned=t.integer->signedness==cc::Signedness::unsigned_integer;
            check(sh_semantic_publish_type(ctx,node,&projection),"semantic type publication failed");
        }
        for (const auto& [node,id]:binding_)
            check(sh_semantic_publish_declaration(ctx,node,symbol(id).descriptor.declaration),
                  "semantic binding publication failed");
        for (const auto& [node,names]:visible_)
            for (const auto& name:names)
                check(sh_semantic_publish_visible(ctx,node,name.c_str()),"semantic visibility publication failed");
        for (const auto& stage:stages_)
            if (stage.conclusion.result==verdict::violated)
                check(sh_semantic_emit(ctx,SH_NONE,"shiba.semantic.stage",
                      (stage.name+": "+stage.conclusion.explanation).c_str(),0),"semantic stage diagnostic failed");
        for (const auto& o:obligations_)
            if (o.resolved && o.proof.result==verdict::violated)
                check(sh_semantic_emit(ctx,o.origin,o.code.c_str(),
                      (o.message+": "+o.proof.explanation).c_str(),0),"semantic obligation diagnostic failed");
    }
};

// Own one provider per context. Dependency-ordered, programmable, first-class
// semantic passes build a fresh database for each semantic revision. An unknown
// prerequisite makes a dependent stage unknown instead of allowing an
// unchecked downstream assertion. A violated prerequisite likewise skips it.
class model {
  public:
    using run_stage = std::function<evidence(database&)>;
    struct stage { std::string name; std::vector<std::string> requires_stages; run_stage run; };
  private:
    std::string name_;
    limits caps_;
    std::vector<stage> stages_;
    std::vector<std::size_t> order_;
    std::unique_ptr<database> latest_;
    sh_context* installed_ = nullptr;
    void resolve() {
        if (stages_.empty()) throw std::invalid_argument("semantic model has no stages");
        order_.clear();
        std::map<std::string,std::size_t,std::less<>> names;
        for (std::size_t i=0;i<stages_.size();++i) names.emplace(stages_[i].name,i);
        std::vector<unsigned> marks(stages_.size(),0);
        auto visit=[&](auto&& self,std::size_t i)->void {
            if (marks[i]==1) throw std::invalid_argument("semantic stage dependency cycle");
            if (marks[i]==2) return;
            marks[i]=1;
            for (const auto& dep:stages_[i].requires_stages) {
                auto p=names.find(dep);
                if (p==names.end()) throw std::invalid_argument("unknown semantic stage dependency: "+dep);
                self(self,p->second);
            }
            marks[i]=2; order_.push_back(i);
        };
        for (std::size_t i=0;i<stages_.size();++i) visit(visit,i);
    }
    static sh_semantic_state invoke(sh_context* ctx,void* raw) noexcept {
        auto& self=*static_cast<model*>(raw);
        self.latest_.reset();
        try {
            auto db=std::make_unique<database>(ctx,self.caps_);
            std::map<std::string,verdict,std::less<>> results;
            for (auto i:self.order_) {
                const auto& s=self.stages_[i];
                bool ready=std::all_of(s.requires_stages.begin(),s.requires_stages.end(),
                    [&](const auto& dep){return results.at(dep)==verdict::satisfied;});
                auto conclusion=ready?s.run(*db):evidence{verdict::unknown,"prerequisite stage not satisfied"};
                results.emplace(s.name,conclusion.result);
                db->record_stage(s.name,std::move(conclusion));
            }
            db->publish(ctx);
            auto status=db->status();
            self.latest_=std::move(db);
            return status;
        } catch (const std::exception& e) { sh_fail(ctx,e.what()); }
        catch (...) { sh_fail(ctx,"semantic model stage failed"); }
        return SH_SEMANTIC_INVALID;
    }
  public:
    explicit model(std::string name,limits caps={}) : name_(std::move(name)),caps_(caps) {
        if (name_.empty() || name_.size()>256 || name_.find('\0')!=name_.npos)
            throw std::invalid_argument("invalid semantic model name");
        if (!caps_.max_stage_count || caps_.max_stage_count>1024)
            throw std::invalid_argument("semantic model stage count outside 1..1024");
    }
    model(const model&)=delete;
    model& operator=(const model&)=delete;
    model(model&&)=delete;
    model& operator=(model&&)=delete;
    void add_stage(stage s) {
        if (installed_ || s.name.empty() || !s.run || s.name.find('\0')!=s.name.npos ||
            stages_.size()>=caps_.max_stage_count ||
            std::any_of(stages_.begin(),stages_.end(),[&](const auto& other){return other.name==s.name;}))
            throw std::invalid_argument("invalid or duplicate semantic model stage");
        std::set<std::string> dependencies;
        for (const auto& dep:s.requires_stages)
            if (dep.empty() || dep.size()>256 || dep.find('\0')!=dep.npos || !dependencies.insert(dep).second)
                throw std::invalid_argument("invalid or duplicate semantic model stage dependency");
        if (s.name.size()>256 || dependencies.size()>caps_.max_stage_count)
            throw std::invalid_argument("semantic model stage descriptor limit");
        stages_.push_back(std::move(s));
    }
    bool install(sh_context* ctx) {
        if (!ctx || installed_) return false;
        resolve();
        if (!sh_semantic_register(ctx,name_.c_str(),invoke,this)) return false;
        installed_=ctx; // even a failed selection leaves a registered borrowed callback
        return sh_semantic_select(ctx,name_.c_str())!=0;
    }
    const database* last_result(const sh_context* ctx) const noexcept {
        return ctx && ctx==installed_ && latest_ && latest_->revision()==sh_semantic_revision(ctx) ?
            latest_.get():nullptr;
    }
};
} // namespace shiba30::semantics
