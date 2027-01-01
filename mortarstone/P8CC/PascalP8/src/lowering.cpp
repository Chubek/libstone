#include "lowering.hpp"

#include <pascalp8/compiler.hpp>

#include <algorithm>
#include <charconv>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pascalp8::detail {
namespace {

using namespace p8code;
using O = Opcode;
using View = std::string_view;
using Node = sh_node;

struct TypeNames { std::vector<std::string> fields, variants; };
struct Variable { Id type, slot; enum Storage { local, capture, global, tls, task } storage=local; };
struct Routine { Id id; enum Mode { sync, async, generator, closure, actor, native } mode=sync; Id callable=none; };
struct Intrinsic { Signature sig; O op; std::vector<std::int64_t> operands; SourceSpan source; };

class Lowerer {
    sh_context* ctx_;
    p8ir::Builder ir_;
    SourceSpan here_{0, 0};
    std::vector<std::size_t> line_starts_{0};
    std::size_t instructions_ = 0;
    Module m_;
    std::map<std::string,Id> types_{{"boolean",boolean},{"integer",i32},{"longint",i64},{"byte",u8},{"word",u16},{"cardinal",u32},{"int64",i64},{"qword",u64},{"i8",i8},{"u8",u8},{"i16",i16},{"u16",u16},{"i32",i32},{"u32",u32},{"i64",i64},{"u64",u64}};
    std::map<Id,TypeNames> names_;
    std::map<std::string,Variable> vars_, globals_;
    std::map<std::string,Routine> routines_;
    std::set<std::string> forward_;
    std::set<Id> loop_counters_;
    std::map<std::string,Intrinsic> intrinsics_;
    std::map<std::string,Id> witnesses_;
    std::map<std::string,Constant> constants_;
    Id current_=none,block_=none,region_=0;
    unsigned arith_=0;
    bool generator_=false;
    std::optional<Variable> result_var_;
    bool result_used_=false;
    struct At {
        SourceSpan& current;
        SourceSpan previous;

        At(SourceSpan& current, SourceSpan next) : current(current), previous(current) {
            current = next;
        }
        At(SourceSpan& current, Node next) : At(current, SourceSpan{next.begin, next.end}) {}
        ~At() { current = previous; }
    };

    [[noreturn]] void fail(const std::string& msg) const {
        const auto line = std::upper_bound(line_starts_.begin(), line_starts_.end(), here_.begin);
        throw Diagnostic(static_cast<std::size_t>(line - line_starts_.begin()),
                         here_.begin - line[-1] + 1, msg, here_.begin, here_.end);
    }
    void must(bool b, const std::string& msg) const { if (!b) fail(msg); }

    static View kind(Node n) {
        const View full(n.kind);
        return full.starts_with("pascalp8.") ? full.substr(9) : full;
    }
    static bool is(Node n, View expected) { return kind(n) == expected; }
    Node get(sh_id id) const {
        Node n{};
        must(sh_get(ctx_, SH_AST, id, &n) != 0, "missing Pascal-P8 AST node");
        return n;
    }
    Node child(Node n, std::size_t index) const {
        must(index < n.count, "missing Pascal-P8 AST child");
        return get(n.children[index]);
    }
    std::string name(Node n) {
        At at(here_, n);
        must(is(n, "name"), "expected identifier");
        return n.text;
    }
    static bool is_string(Node n) { return is(n, "string") || is(n, "escaped-string"); }
    std::string literal(Node n) {
        At at(here_, n);
        must(is_string(n), "expected Pascal string literal");
        if (is(n, "string")) return n.text;
        const View encoded(n.text);
        std::string decoded;
        for (std::size_t i = 0; i < encoded.size(); ++i) {
            char c = encoded[i];
            if (c == '\\') {
                must(++i < encoded.size() && (encoded[i] == '\\' || encoded[i] == '0'),
                     "invalid escaped string in Pascal-P8 AST");
                c = encoded[i] == '0' ? '\0' : '\\';
            }
            decoded += c;
        }
        return decoded;
    }
    Word number(Node n) {
        At at(here_, n);
        must(is(n, "number"), "expected unsigned decimal integer");
        const View digits(n.text);
        Word value = 0;
        const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), value);
        must(parsed.ec == std::errc{} && parsed.ptr == digits.data() + digits.size(), "integer literal overflow");
        return value;
    }
    Id index(Node n) {
        const auto value = number(n);
        At at(here_, n);
        must(value < none, "descriptor index overflow");
        return static_cast<Id>(value);
    }
    void feature(Word bits){m_.required|=bits;for(bool again=true;again;){auto old=m_.required;for(auto p:profiles)if(m_.required&p.bit)m_.required|=p.dependencies;again=old!=m_.required;}}
    Id intern(Type t){
        if(auto d=kind_decl(t.kind))feature(d->feature);
        if(t.kind==Kind::own||t.kind==Kind::builder||t.kind==Kind::buffer)feature(2);
        if(closure_kind(t.kind))feature(4);
        if(t.kind==Kind::future)feature(8);
        if(t.kind==Kind::tx||t.kind==Kind::rx)feature(16);
        for(Id i=0;i<m_.types.size();++i)if(m_.types[i]==t)return i;
        must(m_.types.size()<max_items,"type budget exceeded");m_.types.push_back(std::move(t));return static_cast<Id>(m_.types.size()-1);
    }
    Id unary(Kind k,Id t=0){return intern({k,t,{}});}
    Id record(std::vector<Id> v){return intern({Kind::record,0,{std::move(v)}});}
    Id sum(std::vector<std::vector<Id>> v){return intern({Kind::sum,0,std::move(v)});}
    Id unit(){return record({});}
    Id future(Id t){return unary(Kind::future,t);}
    Id text_type(){return unary(Kind::utf8);}
    Type type(Id t) const {return at(m_.types,t);}
    bool copy(Id t) const {return copy_type(at(m_.types,t));}
    Id named_type(const std::string& n) const {auto i=types_.find(n);must(i!=types_.end(),"unknown type '"+n+"'");return i->second;}
    Routine routine(const std::string& n) const {auto i=routines_.find(n);must(i!=routines_.end(),"unknown routine '"+n+"'");return i->second;}
    Id signature(Signature s){for(Id i=0;i<m_.signatures.size();++i)if(m_.signatures[i]==s)return i;
        must(m_.signatures.size()<max_items,"signature budget exceeded");m_.signatures.push_back(std::move(s));return static_cast<Id>(m_.signatures.size()-1);}
    Signature sig(Routine r) const {return at(m_.signatures,r.mode==Routine::native?at(m_.imports,r.id):at(m_.functions,r.id).signature);}
    Function& fn(){return m_.functions[current_];}
    const Function& fn() const {return m_.functions[current_];}
    Id newblock(std::vector<StackType> input={}){
        must(fn().blocks.size()<max_items,"block budget exceeded");fn().blocks.push_back({std::move(input),{}});return static_cast<Id>(fn().blocks.size()-1);}
    void emit(O op,std::vector<std::int64_t> args={}){
        must(block_!=none,"unreachable statement");auto info=lookup(op);
        must(info&&args.size()==operand_count(*info),"invalid instruction operand count");
        must(++instructions_<=max_code,"instruction budget exceeded");feature(info->requires_mask);
        ir_.append(current_,block_,op,std::move(args),here_);
        if(info->terminator)block_=none;
    }
    void jump(Id b){emit(O::UJP,{b});}
    Id slot(Id t){const auto& sg=m_.signatures[fn().signature];auto n=sg.params.size()+fn().captures.size()+fn().locals.size();
        must(n<max_stack,"frame budget exceeded");fn().locals.push_back(t);return static_cast<Id>(n);}
    Variable var(const std::string& n) const {
        if(auto i=vars_.find(n);i!=vars_.end())return i->second;
        if(auto i=globals_.find(n);i!=globals_.end())return i->second;
        fail("unknown variable '"+n+"'");
    }
    void declare(const std::string& n,Variable v){must(!vars_.contains(n)&&!constants_.contains(n)&&!types_.contains(n),"duplicate/conflicting variable '"+n+"'");vars_[n]=v;}
    void discard(Id t){emit(copy(t)?O::POP:O::DROP,copy(t)?std::vector<std::int64_t>{}:std::vector<std::int64_t>{t});}
    void place(Variable v){
        switch(v.storage){case Variable::local:emit(O::LDA,{0,v.slot});break;case Variable::capture:emit(O::UPLDA,{v.slot});break;
        case Variable::global:emit(O::GLDA,{v.slot});break;case Variable::tls:emit(O::TLS_LDA,{v.slot});break;case Variable::task:emit(O::TASK_LDA,{v.slot});break;}
    }
    void load(Variable v,bool move=false) {
        must(!move||v.storage!=Variable::local||!loop_counters_.contains(v.slot),"cannot move active for counter");
        if(v.storage==Variable::local){
            if(fn().async)emit(move?O::FRAME_TAK:O::FRAME_LOD,{v.slot});
            else emit(move?O::TAK:O::LOD,{0,v.slot});
        }else if(v.storage==Variable::capture)emit(move?O::UPTAK:O::UPLOD,{v.slot});
        else if(v.storage==Variable::global)emit(move?O::GTAK:O::GLOD,{v.slot});
        else{must(!move,"thread/task-local values are not movable");place(v);emit(O::P_LOD,{v.type});}
    }
    void store_value(Variable v,bool init){
        must(v.storage!=Variable::local||!loop_counters_.contains(v.slot),"cannot modify active for counter");
        if(v.storage==Variable::local){
            if(fn().async)emit(init?O::FRAME_STR:O::FRAME_REPL,{v.slot});
            else emit(init?O::STR:O::REPL,{0,v.slot});
        }else if(v.storage==Variable::capture)emit(init?O::UPSTR:O::UPREPL,{v.slot});
        else if(v.storage==Variable::global)emit(init?O::GSTR:O::GREPL,{v.slot});
        else {must(!init,"thread/task storage is already initialized");place(v);emit(O::SWAP);emit(O::P_REPL,{v.type});}
        if(!init)discard(v.type);
    }
    void constant(Id t,Word bits) {
        Constant c{t,bits};Id id=0;
        for(;id<m_.constants.size();++id)if(m_.constants[id]==c)break;
        if(id==m_.constants.size()){must(id<max_items,"constant budget exceeded");m_.constants.push_back(c);}
        emit(O::LDC,{t,id});
    }
    Id constant_id(Id t,Word bits){Constant c{t,bits};for(Id i=0;i<m_.constants.size();++i)if(m_.constants[i]==c)return i;
        must(m_.constants.size()<max_items,"constant budget exceeded");m_.constants.push_back(c);return static_cast<Id>(m_.constants.size()-1);}
    Id string_value(std::string s){
        auto t=text_type();must(m_.texts.size()<max_items,"text pool limit");auto i=static_cast<Id>(m_.texts.size());m_.texts.push_back(std::move(s));constant(t,i);return t;
    }
    void same(Id actual,Id expected){must(actual==expected,"type mismatch (type "+std::to_string(actual)+", expected "+std::to_string(expected)+")");}
    void same(const std::vector<Id>& a,const std::vector<Id>& b){must(a==b,"argument/result type or arity mismatch");}
    Id one(std::vector<Id> r){must(r.size()==1,"expected one value");return r[0];}
    void enum_member(Id t, Id ordinal, Node n) {
        At at(here_, n);
        auto member = name(n);
        must(!constants_.contains(member), "duplicate enumeration member");
        constants_[std::move(member)] = {t, ordinal};
    }
    Id type_spec(Node n) {
        At at(here_, n);
        if (is(n, "set-type")) {
            same(type_spec(child(n, 0)), u8);
            return intern({Kind::set64, u8, {}});
        }
        if (is(n, "enum-type")) {
            const auto names = child(n, 0);
            const auto t = intern({Kind::enumeration, static_cast<Id>(names.count), {}});
            for (Id i = 0; i < names.count; ++i) enum_member(t, i, child(names, i));
            return t;
        }
        if (is(n, "array-type")) {
            const auto size = index(child(n, 0));
            const auto element = type_spec(child(n, 1));
            must(size && size <= max_items, "array length outside profile");
            return intern({Kind::array, size, {std::vector<Id>(size, element)}});
        }
        if (is(n, "record-type")) {
            std::vector<Id> fields;
            TypeNames names;
            for (std::size_t i = 0; i < n.count; ++i) {
                const auto group = child(n, i);
                const auto ids = child(group, 0);
                const auto t = type_spec(child(group, 1));
                for (std::size_t j = 0; j < ids.count; ++j) {
                    const auto field = child(ids, j);
                    At field_at(here_, field);
                    const auto label = name(field);
                    must(std::find(names.fields.begin(), names.fields.end(), label) == names.fields.end(),
                         "duplicate field '" + label + "'");
                    names.fields.push_back(label);
                    fields.push_back(t);
                }
            }
            const auto id = record(std::move(fields));
            if (!names.fields.empty()) {
                if (names_.contains(id))
                    must(names_[id].fields == names.fields, "identical record layout has different field names");
                names_[id] = std::move(names);
            }
            return id;
        }
        if (is(n, "sum-type")) {
            std::vector<std::vector<Id>> variants;
            TypeNames names;
            for (std::size_t i = 0; i < n.count; ++i) {
                const auto variant = child(n, i);
                const auto label = name(child(variant, 0));
                must(std::find(names.variants.begin(), names.variants.end(), label) == names.variants.end(),
                     "duplicate variant");
                names.variants.push_back(label);
                auto& fields = variants.emplace_back();
                for (std::size_t j = 1; j < variant.count; ++j)
                    fields.push_back(type_spec(child(variant, j)));
            }
            const auto id = sum(std::move(variants));
            if (names_.contains(id))
                must(names_[id].variants == names.variants, "identical sum layout has different variant names");
            names_[id] = std::move(names);
            return id;
        }

        const std::string label(n.text);
        if (is(n, "callable-type")) {
            const auto r = routine(name(child(n, 0)));
            must(r.callable != none && ((label == "closure" && r.mode == Routine::closure) ||
                 (label == "generator" && r.mode == Routine::generator)), "incompatible callable type");
            return r.callable;
        }
        if (is(n, "applied-type")) {
            const auto arg = type_spec(child(n, 0));
            if (label == "session")
                return intern({Kind::session_endpoint, arg, {{index(child(n, 1)), index(child(n, 2))}}});
            if (label == "option") return sum({{}, {arg}});
            if (label == "send_status") return sum({{}, {arg}, {arg}});
            if (label == "outcome" || label == "recv_status") return sum({{arg}, {}, {}});
            if (label == "own") return unary(Kind::own, arg);
            if (label == "future") return future(arg);
            if (label == "tx") return unary(Kind::tx, arg);
            if (label == "rx") return unary(Kind::rx, arg);
            if (label == "builder") return unary(Kind::builder, arg);
            if (label == "buffer") return unary(Kind::buffer, arg);
            if (const auto* d = kind_decl(label); d && d->typed) return unary(d->kind, arg);
            fail("unknown parameterized type '" + label + "'");
        }
        must(is(n, "named-type") || is(n, "name"), "expected type");
        if (label == "unit") return unit();
        if (label == "string" || label == "utf8") return text_type();
        if (label == "char" || label == "unicodechar")
            return intern({Kind::character, label == "char" ? 8u : 32u, {}});
        if (const auto* d = kind_decl(label); d && !d->typed && d->kind != Kind::behavior &&
            d->kind != Kind::session_endpoint && d->kind != Kind::array && d->kind != Kind::enumeration)
            return unary(d->kind);
        return named_type(label);
    }
    void type_decl(Node n) {
        const auto label = name(child(n, 0));
        must(!types_.contains(label) && !constants_.contains(label) && !routines_.contains(label) &&
             !intrinsics_.contains(label) && !globals_.contains(label), "duplicate/conflicting type name");
        const auto spec = child(n, 1);
        if (View(n.text) != "recursive") {
            types_[label] = type_spec(spec);
            return;
        }
        must(m_.types.size() < max_items, "type budget exceeded");
        const auto id = static_cast<Id>(m_.types.size());
        // A unique sentinel reserves the ID before lowering references to it.
        m_.types.push_back({Kind::record, none, {{}}});
        types_[label] = id;
        const auto actual = type_spec(spec);
        must(actual == m_.types.size() - 1 && actual != id,
             "recursive declaration needs fresh aggregate layout");
        auto descriptor = type(actual);
        must(descriptor.kind == Kind::sum || descriptor.kind == Kind::record, "recursive type must be aggregate");
        m_.types[id] = std::move(descriptor);
        m_.types.pop_back();
        if (names_.contains(actual)) {
            names_[id] = std::move(names_[actual]);
            names_.erase(actual);
        }
    }
    Id variant(Id t, Node n) {
        At at(here_, n);
        if (is(n, "number")) {
            const auto v = index(n);
            must(v < type(t).variants.size(), "variant index out of range");
            return v;
        }
        const auto label = name(n);
        const auto i = names_.find(t);
        must(i != names_.end(), "unnamed sum: use numeric variant");
        const auto j = std::find(i->second.variants.begin(), i->second.variants.end(), label);
        must(j != i->second.variants.end(), "unknown variant '" + label + "'");
        return static_cast<Id>(j - i->second.variants.begin());
    }
    Variable designator_base(Node n) {
        At at(here_, n);
        return var(name(is(n, "designator") ? child(n, 0) : n));
    }
    Id projection(Variable v, Node n) {
        At at(here_, n);
        place(v);
        auto t = v.type;
        if (!is(n, "designator")) return t;
        for (std::size_t k = 1; k < n.count; ++k) {
            const auto selector = child(n, k);
            At selector_at(here_, selector);
            const auto desc = type(t);
            if (is(selector, "field")) {
                must(desc.kind == Kind::record || desc.kind == Kind::guard, "field selection needs a record or guard");
                const auto target = child(selector, 0);
                Id field;
                if (is(target, "number")) field = index(target);
                else {
                    const auto label = name(target);
                    const auto i = names_.find(t);
                    must(i != names_.end(), "unnamed record: use field index");
                    const auto j = std::find(i->second.fields.begin(), i->second.fields.end(), label);
                    must(j != i->second.fields.end(), "unknown field '" + label + "'");
                    field = static_cast<Id>(j - i->second.fields.begin());
                }
                if (desc.kind == Kind::record) {
                    must(field < desc.variants[0].size(), "field out of range");
                    t = desc.variants[0][field];
                } else {
                    must(field == 0, "indirection has only field zero");
                    t = desc.arg;
                }
                emit(O::P_FIELD, {field});
            } else {
                must(is(selector, "index") && desc.kind == Kind::array, "indexing needs fixed array");
                const auto ix = one(expr(child(selector, 0)));
                if (ix != u64) {
                    must(integer(type(ix)), "integer index required");
                    emit(O::CONV, {ix, u64, 0});
                }
                t = desc.variants[0][0];
                emit(O::P_INDEX, {t});
            }
        }
        return t;
    }
    std::vector<Id> invoke_routine(Routine r,const std::vector<Id>& a){
        auto s=sig(r);same(a,s.params);
        switch(r.mode){
        case Routine::sync:emit(O::CAL,{r.id,0});return s.results;
        case Routine::native:emit(O::CAL_NATIVE,{r.id});return s.results;
        case Routine::async:emit(O::A_NEW,{r.id});return {future(s.results[0])};
        case Routine::generator:emit(O::GEN_NEW,{r.id});return {r.callable};
        default:fail("closure/actor requires explicit construction");
        }
    }
    Id await_value(Id t){
        must(fn().async&&!generator_,"await requires an async body");auto d=type(t);must(d.kind==Kind::future,"await expects future");
        auto pending=slot(t),ready=newblock({{d.arg,none}});auto state=static_cast<Id>(fn().resumes.size());fn().resumes.push_back({pending,ready});
        emit(O::AWAIT,{pending,ready,state});block_=ready;return d.arg;
    }
    std::vector<Id> channel_op(const std::string& n,const std::vector<Id>& a){
        must(!a.empty(),"channel operation requires endpoint");auto t=type(a[0]);auto elem=t.arg;
        bool sending=n=="send"||n=="try_send"||n=="offer_send"||n=="tell"||n=="try_tell";
        if(sending){
            must(t.kind==Kind::tx||t.kind==Kind::actor_ref,"expected sender");same(a,{a[0],elem});
            auto status=sum({{},{elem},{elem}});
            if(n=="try_send"||n=="try_tell"){emit(n=="try_send"?O::CHAN_TRY_SEND:O::ACTOR_TRY_TELL);return {a[0],status};}
            if(n=="offer_send"){emit(O::OFFER_SEND);return {unary(Kind::send_offer,elem)};}
            emit(n=="tell"?O::ACTOR_TELL:O::CHAN_SEND);return {future(record({a[0],status}))};
        }
        must(a.size()==1&&(t.kind==Kind::rx||t.kind==Kind::mailbox),"expected receiver");
        if(n=="try_receive"){auto status=sum({{elem},{},{}});emit(O::CHAN_TRY_RECV);return {a[0],status};}
        if(n=="offer_receive"){emit(O::OFFER_RECV);return {unary(Kind::recv_offer,elem)};}
        emit(t.kind==Kind::mailbox?O::ACTOR_RECV:O::CHAN_RECV);return {future(record({a[0],sum({{},{elem}})}))};
    }
    void offer_result_types(Id id){
        auto t=type(id);
        if(t.kind==Kind::send_offer)record({unary(Kind::tx,t.arg),sum({{},{t.arg},{t.arg}})});
        else if(t.kind==Kind::recv_offer)record({unary(Kind::rx,t.arg),sum({{},{t.arg}})});
        else must(t.kind==Kind::timer_offer,"invalid select offer");
    }
    Id select_layout(const std::vector<Id>& a){
        must(!a.empty()&&a.size()<=64,"select arity outside profile");
        unit();for(auto o:a)offer_result_types(o);auto layout=record(a);std::vector<std::vector<Id>> v;
        for(std::size_t i=0;i<a.size();++i){std::vector<Id> fields{offer_result(m_,a[i])};for(std::size_t j=0;j<a.size();++j)if(i!=j)fields.push_back(a[j]);v.push_back(std::move(fields));}
        sum(v);return layout;
    }
    std::vector<Id> args(Node operands, std::size_t start = 0) {
        std::vector<Id> values;
        for (auto i = start; i < operands.count; ++i)
            values.push_back(one(expr(child(operands, i))));
        return values;
    }
    std::vector<Id> builtin(const std::string& n, Node call, Node operands) {
        auto operand = [&](std::size_t i) { return child(operands, i); };
        auto arity = [&](std::size_t min, std::size_t max) {
            must(operands.count >= min && operands.count <= max, "argument arity mismatch for " + n);
        };
        auto value = [&](std::size_t i) { return one(expr(operand(i))); };
        auto projected = [&](std::size_t i) {
            const auto target = operand(i);
            return projection(designator_base(target), target);
        };
        if (n == "witness_call") {
            arity(2, max_stack);
            const auto w = witnesses_.find(name(operand(0)));
            must(w != witnesses_.end(), "unknown witness");
            const auto method = index(operand(1));
            const auto& desc = m_.witnesses[w->second];
            must(method < desc.methods.size(), "witness method out of range");
            const auto sig = at(m_.signatures, desc.signature);
            same(args(operands, 2), sig.params);
            emit(O::CALV, {desc.signature, w->second, method});
            return sig.results;
        }
        if (n == "cell_read" || n == "cell_write") {
            const bool write = n == "cell_write";
            arity(write ? 2 : 1, write ? 2 : 1);
            const auto d = type(projected(0));
            must(d.kind == Kind::cell, "expected cell place");
            must(copy(d.arg), "cell access profile requires Copy payload");
            emit(O::CELL_BORROW, {write ? 1 : 0, 0});
            const auto result = unary(Kind::cell_result, d.arg);
            const auto success = newblock({{result, 0}}), failure = newblock({{result, 1}});
            const auto table = static_cast<Id>(fn().case_tables.size());
            fn().case_tables.push_back({success, failure});
            emit(O::ADT_SWITCH, {result, table});
            block_ = failure;
            emit(O::TRAP, {3});
            block_ = success;
            emit(O::ADT_UNPACK, {result, 0});
            if (write) {
                same(value(1), d.arg);
                emit(O::RREPL, {d.arg});
                discard(d.arg);
                emit(O::BEND);
                return {};
            }
            emit(O::RLOD, {d.arg});
            emit(O::SWAP);
            emit(O::BEND);
            return {d.arg};
        }
        if (n == "atomic_load" || n == "atomic_store" || n == "atomic_add" || n == "atomic_cas") {
            const bool loading = n == "atomic_load", storing = n == "atomic_store", cas = n == "atomic_cas";
            const std::size_t required = loading ? 1 : cas ? 3 : 2;
            arity(required, required + (cas ? 2 : 1));
            must(!cas || operands.count != 4, "atomic_cas requires both success and failure orders");
            const auto t = projected(0);
            const auto d = type(t);
            must(d.kind == Kind::atomic, "atomic operation needs atomic place");
            emit(O::BRS, {0});
            if (!loading) same(value(1), d.arg);
            if (cas) same(value(2), d.arg);
            const Id order = operands.count > required ? index(operand(required)) : 0;
            const Id failorder = operands.count > required + 1 ? index(operand(required + 1)) : 0;
            if (order || failorder) feature(8192);
            if (loading) emit(O::AT_LOAD, {t, order});
            else if (storing) emit(O::AT_STORE, {t, order});
            else if (cas) emit(O::AT_CAS, {t, order, failorder});
            else emit(O::AT_RMW, {t, 0, order});
            if (storing) { emit(O::BEND); return {}; }
            if (cas) {
                const Variable tmp{d.arg, slot(d.arg)};
                store_value(tmp, true);
                emit(O::SWAP);
                emit(O::BEND);
                load(tmp, true);
                return {boolean, d.arg};
            }
            emit(O::SWAP);
            emit(O::BEND);
            return {d.arg};
        }
        if (n == "read_managed") {
            arity(1, 1);
            const auto d = type(projected(0));
            must(d.kind == Kind::rc || d.kind == Kind::arc || d.kind == Kind::gc, "expected managed value");
            emit(O::BRS, {0});
            emit(O::R_FIELD, {0, 0});
            emit(O::RLOD, {d.arg});
            const Variable tmp{d.arg, slot(d.arg)};
            store_value(tmp, true);
            emit(O::BJOIN);
            emit(O::BEND);
            load(tmp, true);
            return {d.arg};
        }
        if (n == "move" || n == "clone" || n == "borrow" || n == "slice_get" ||
            n == "slice_len" || n == "slice_subget") {
            const std::size_t count = n == "slice_subget" ? 4 : n == "slice_get" ? 2 : 1;
            arity(count, count);
            const auto target = operand(0);
            const auto v = designator_base(target);
            if (n == "move") {
                if (is(target, "designator")) {
                    const auto t = projection(v, target);
                    emit(O::P_TAK, {t});
                    return {t};
                }
                load(v, true);
                return {v.type};
            }
            if (n == "clone") {
                must(is(target, "name") && (v.storage == Variable::local || v.storage == Variable::capture),
                     "clone requires local or capture");
                must(clone_type(type(v.type)), "type lacks Clone");
                if (copy(v.type)) load(v);
                else {
                    load(v, true);
                    emit(O::CLONE, {v.type});
                    store_value(v, true);
                }
                return {v.type};
            }
            const auto t = projection(v, target);
            if (n == "borrow") {
                emit(O::BRS, {0});
                emit(O::RLOD, {t});
                emit(O::SWAP);
                emit(O::BEND);
                return {t};
            }
            const auto d = type(t);
            must(d.kind == Kind::array || d.kind == Kind::buffer, "slice requires array or buffer");
            const auto elem = d.kind == Kind::array ? d.variants[0][0] : d.arg;
            if (d.kind == Kind::array) {
                emit(O::BRS, {0});
                emit(O::SLICE_MAKE, {elem});
            } else emit(O::BUF_BORROW, {0, 0});
            auto slice_index = [&](std::size_t i) {
                if (const auto ix = value(i); ix != u64) emit(O::CONV, {ix, u64, 0});
            };
            if (n == "slice_subget") {
                slice_index(1);
                slice_index(2);
                emit(O::SLICE_SUB, {elem});
            }
            if (n == "slice_len") emit(O::SLICE_LEN);
            else {
                slice_index(count - 1);
                emit(O::SLICE_GET, {elem});
            }
            emit(O::SWAP);
            emit(O::SLICE_END);
            return {n == "slice_len" ? u64 : elem};
        }
        if (n == "closure" || n == "stackclosure") {
            arity(1, max_stack);
            const auto r = routine(name(operand(0)));
            must(r.mode == Routine::closure, "expected capturing routine");
            same(args(operands, 1), m_.functions[r.id].captures);
            const auto k = type(r.callable).kind;
            const auto mode = k == Kind::closure_shared ? 0 : k == Kind::closure_mut ? 1 : 2;
            if (n == "closure") emit(O::CLNEW_HEAP, {r.id, r.id, mode});
            else emit(O::CLNEW_STACK, {r.id, r.id, mode, region_});
            return {r.callable};
        }
        if (n == "call" || n == "invoke") {
            arity(1, max_stack);
            Id t;
            if (n == "invoke") {
                t = projected(0);
                const auto k = type(t).kind;
                must(k == Kind::closure_shared || k == Kind::closure_mut, "invoke requires Fn/FnMut place");
                emit(k == Kind::closure_mut ? O::BRM : O::BRS, {0});
            } else t = value(0);
            const auto d = type(t);
            must(closure_kind(d.kind), "expected closure");
            const auto sid = at(m_.functions, d.arg).signature;
            const auto s = at(m_.signatures, sid);
            same(args(operands, 1), s.params);
            if (n == "call") emit(O::CALC_O, {sid});
            else {
                emit(d.kind == Kind::closure_mut ? O::CALC_M : O::CALC_S, {sid});
                must(s.results.size() <= 1, "borrowed call supports at most one result");
                if (!s.results.empty()) emit(O::SWAP);
                emit(O::BEND);
            }
            return s.results;
        }
        if (n == "channel" || n == "mobile_channel" || n == "buffer_new" || n == "open_session") {
            must(is(call, "typed-call"), "expected type argument for " + n);
            const auto t = type_spec(child(call, 1));
            if (n == "open_session") {
                arity(0, 0);
                feature(2048);
                const auto actions = protocol(m_, t);
                for (Id i = 0; i <= actions.size(); ++i)
                    for (Id role = 0; role < 2; ++role) intern({Kind::session_endpoint, t, {{i, role}}});
                emit(O::SESSION_NEW, {t});
                return {session_type(m_, t, 0, 0), session_type(m_, t, 0, 1)};
            }
            const auto actual = args(operands);
            if (n == "buffer_new") {
                same(actual, {u64});
                emit(O::BUF_NEW, {t});
                return {unary(Kind::builder, t)};
            }
            same(actual, {u32});
            const auto k = type(t).kind;
            if (n == "mobile_channel" || k == Kind::tx || k == Kind::rx || k == Kind::actor_ref) feature(32);
            emit(O::CHAN_NEW, {t});
            return {unary(Kind::tx, t), unary(Kind::rx, t)};
        }
        if (n == "spawn_actor") {
            arity(3, 3);
            const auto r = routine(name(operand(0)));
            must(r.mode == Routine::actor, "expected actor routine");
            const auto s = sig(r);
            same(value(1), s.params[0]);
            constant(r.callable, 0);
            same(value(2), u32);
            const auto message = type(s.params[1]).arg;
            emit(O::ACTOR_SPAWN, {r.id, message});
            return {unary(Kind::actor_ref, message)};
        }
        if (n == "command_template" || n == "shell") {
            const bool shell = n == "shell";
            arity(shell ? 1 : 2, max_code);
            CommandDesc d{literal(operand(0)), shell ? 0 : index(operand(1)), {}};
            must(d.arity <= 1024, "template arity limit");
            for (std::size_t i = shell ? 1 : 2; i < operands.count; ++i) {
                const auto argument = operand(i);
                if (shell || is_string(argument)) d.args.push_back({none, literal(argument)});
                else {
                    const auto slot = index(argument);
                    must(slot < d.arity, "template slot out of range");
                    d.args.push_back({slot, {}});
                }
            }
            const auto layout = shell ? unit() : record(std::vector<Id>(d.arity, text_type()));
            const auto ct = unary(Kind::command_template, layout);
            must(m_.commands.size() < max_items, "command pool limit");
            const auto id = static_cast<Id>(m_.commands.size());
            m_.commands.push_back(std::move(d));
            constant(ct, id);
            if (!shell) return {ct};
            emit(O::CMD_BIND, {layout});
            return {sum({{unary(Kind::command)}, {i32}})};
        }
        if (n == "stack_value") {
            arity(2, 2);
            const auto spec = operand(0);
            Id t;
            if (is(spec, "group") && is(child(spec, 0), "name")) {
                t = intern({Kind::enumeration, 1, {}});
                enum_member(t, 0, child(spec, 0));
            } else t = type_spec(spec);
            must(copy(t), "stack_value requires Copy type");
            must(region_ == 0, "nested temporary region not supported");
            const auto r = static_cast<Id>(instructions_ + 1);
            emit(O::REG_ENTER, {r});
            region_ = r;
            emit(O::ALLOCA, {t, r});
            emit(O::BINIT, {r});
            same(value(1), t);
            emit(O::RINIT, {t});
            emit(O::RLOD, {t});
            emit(O::SWAP);
            emit(O::BEND);
            emit(O::REG_LEAVE, {r});
            region_ = 0;
            return {t};
        }
        auto a = args(operands);
        if (n == "assert") {
            same(a, {boolean});
            const auto failure = newblock(), success = newblock();
            emit(O::FJP, {failure, success});
            block_ = failure;
            emit(O::TRAP, {4});
            block_ = success;
            return {};
        }
        if(n=="send"||n=="try_send"||n=="receive"||n=="try_receive"||n=="offer_send"||n=="offer_receive"||n=="tell"||n=="try_tell")return channel_op(n,a);
        if(n=="box"||n=="rc_new"||n=="arc_new"||n=="gc_new"||n=="cell_new"||n=="mutex_new"){
            auto t=one(a);auto op=n=="box"?O::BOX:n=="rc_new"?O::RC_NEW:n=="arc_new"?O::ARC_NEW:n=="gc_new"?O::GC_NEW:n=="cell_new"?O::CELL_NEW:O::MUTEX_NEW;
            auto k=n=="box"?Kind::own:n=="rc_new"?Kind::rc:n=="arc_new"?Kind::arc:n=="gc_new"?Kind::gc:n=="cell_new"?Kind::cell:Kind::mutex;emit(op,{t});return {unary(k,t)};
        }
        if(n=="unbox"||n=="pin"||n=="unpin"){
            auto t=one(a);auto d=type(t);
            if(n=="unpin"){must(d.kind==Kind::pinned,"expected pinned owner");emit(O::PIN_INTO,{type(d.arg).arg});return {d.arg};}
            must(d.kind==Kind::own,"expected owned value");emit(n=="pin"?O::PIN_NEW:O::UNBOX,{d.arg});return {n=="pin"?unary(Kind::pinned,t):d.arg};
        }
        if(n=="buffer_put"||n=="buffer_seal"){must(!a.empty()&&type(a[0]).kind==Kind::builder,"expected buffer builder");auto t=type(a[0]).arg;
            if(n=="buffer_put"){same(a,{a[0],t});emit(O::BUF_PUT,{t});return {a[0]};}
            must(a.size()==1,"buffer_seal arity");emit(O::BUF_SEAL,{t});return {unary(Kind::buffer,t)};
        }
        if(n=="timer"||n=="offer_timer"){same(a,{u64});emit(n=="timer"?O::TIMER_NEW:O::OFFER_TIMER,n=="timer"?std::vector<std::int64_t>{0}:std::vector<std::int64_t>{});return {n=="timer"?future(unit()):unary(Kind::timer_offer)};}
        if(n=="nursery"){must(a.empty(),"nursery takes no arguments");emit(O::NURS_ENTER,{0});return {unary(Kind::nursery)};}
        if(n=="spawn"){must(a.size()==2&&type(a[0]).kind==Kind::nursery&&type(a[1]).kind==Kind::future,"spawn requires nursery and future");emit(O::TASK_SPAWN,{0});return {a[0],unary(Kind::join,type(a[1]).arg)};}
        if(n=="join"||n=="cancel"){auto t=one(a);must(type(t).kind==Kind::join,"expected join handle");emit(n=="join"?O::TASK_JOIN:O::TASK_CANCEL);return {n=="join"?future(sum({{type(t).arg},{},{}})):t};}
        if(n=="close_nursery"){same(a,{unary(Kind::nursery)});emit(O::NURS_EXIT);return {future(unit())};}
        if(n=="close_sender"||n=="close_receiver"){auto t=one(a);must(type(t).kind==(n=="close_sender"?Kind::tx:Kind::rx),"wrong endpoint direction");emit(n=="close_sender"?O::CHAN_CLOSE_TX:O::CHAN_CLOSE_RX);return {};}
        if(n=="clone_sender"){auto t=one(a);must(type(t).kind==Kind::tx,"expected sender");emit(O::CHAN_CLONE_TX);return {t,t};}
        if(n=="select"){auto layout=select_layout(a);unary(Kind::select_set,layout);emit(O::SELECT_NEW,{layout});emit(O::SELECT_AWAIT);return {future(choice_type(m_,layout))};}
        if(n=="cancel_offer"){auto t=type(one(a));emit(O::OFFER_CANCEL);if(t.kind==Kind::send_offer)return {unary(Kind::tx,t.arg),t.arg};if(t.kind==Kind::recv_offer)return {unary(Kind::rx,t.arg)};must(t.kind==Kind::timer_offer,"expected offer");return {u64};}
        if(n=="session_send"||n=="session_receive"){
            must(!a.empty(),"expected session endpoint");auto t=type(a[0]);must(t.kind==Kind::session_endpoint,"expected session endpoint");auto state=t.variants[0][0],role=t.variants[0][1];auto actions=protocol(m_,t.arg);must(state<actions.size(),"completed session");
            auto action=type(actions[state]);bool send=n=="session_send";must(send==((action.kind==Kind::tx)!=(role!=0)),"incorrect session action");if(send)same(a,{a[0],action.arg});else must(a.size()==1,"receive arity");
            auto next=intern({Kind::session_endpoint,t.arg,{{state+1,role}}});auto result=send?sum({{next},{}}):sum({{next,action.arg},{}});emit(O::SESSION_ADVANCE,{send?0:1});return {future(result)};
        }
        if(n=="next"){auto g=one(a);auto t=type(g);must(t.kind==Kind::generator,"expected generator");auto r=m_.signatures[m_.functions[t.arg].signature].results[0];emit(O::GEN_NEXT);return {sum({{t.variants[0][0],g},{r}})};}
        if(n=="regex"){same(a,{text_type()});emit(O::LDI,{u32,0});emit(O::RX_COMPILE,{0});return {sum({{unary(Kind::regex)},{i32}})};}
        if(n=="regex_match"||n=="regex_find"){auto rx=unary(Kind::regex),str=text_type();same(a,{rx,str});emit(n=="regex_match"?O::RX_ISMATCH:O::RX_FIND);return {rx,str,n=="regex_match"?boolean:sum({{},{record({u64,u64})}})};}
        if(n=="lock"){auto t=type(one(a));must(t.kind==Kind::mutex,"expected mutex");emit(O::LOCK);return {future(unary(Kind::guard,t.arg))};}
        if(n=="unlock"){auto t=type(one(a));must(t.kind==Kind::guard,"expected guard");emit(O::UNLOCK);return {unary(Kind::mutex,t.arg)};}
        if(n=="bind_command"){
            must(!a.empty()&&type(a[0]).kind==Kind::command_template,"expected command template");auto layout=type(a[0]).arg;
            same(std::vector<Id>(a.begin()+1,a.end()),type(layout).variants[0]);emit(O::CMD_BIND,{layout});return {sum({{unary(Kind::command)},{i32}})};
        }
        if(n=="ord"){auto t=one(a);emit(O::ORD,{t});return {i64};}
        if(n=="chr"||n=="unicodechr"){same(a,{u32});auto t=intern({Kind::character,n=="chr"?8u:32u,{}});emit(O::CHR,{t});return {t};}
        if(n=="set_empty"||n=="set_add"||n=="set_remove"||n=="set_contains"||n=="set_union"||n=="set_intersection"||n=="set_difference"||n=="set_subset"||n=="set_range"){
            auto t=intern({Kind::set64,u8,{}});O code=O::S_NEW;
            if(n=="set_empty")same(a,{});
            else if(n=="set_range"){same(a,{u8,u8});code=O::S_RANGE;}
            else if(n=="set_add"||n=="set_remove"||n=="set_contains"){same(a,{t,u8});code=n=="set_add"?O::S_ADD:n=="set_remove"?O::S_REMOVE:O::S_MEM;}
            else{same(a,{t,t});code=n=="set_union"?O::S_UNION:n=="set_intersection"?O::S_INTERSECT:n=="set_difference"?O::S_DIFF:O::S_SUBSET;}
            emit(code,{t});return {code==O::S_MEM||code==O::S_SUBSET?boolean:t};
        }
        if(n=="actor_self"){must(a.empty(),"actor_self takes no arguments");emit(O::ACTOR_SELF);return {unary(Kind::actor_ref,actor_message(m_,current_))};}
        if(n=="event_wait"){same(a,{unary(Kind::event_cap),u64});emit(O::EVENT_WAIT,{0});return {a[0],future(u64)};}
        if(n=="process_spawn"){same(a,{unary(Kind::process_cap),unary(Kind::command)});emit(O::PROC_SPAWN,{0});return {a[0],sum({{unary(Kind::process)},{i32}})};}
        if(n=="process_wait"){same(a,{unary(Kind::process)});emit(O::PROC_WAIT);return {future(record({a[0],i32}))};}
        fail("unknown function '"+n+"'");
    }
    bool negative(Node n) const { return is(n, "unary") && View(n.text) == "-"; }
    bool decimal(Node n) const {
        return is(n, "number") || (negative(n) && is(child(n, 0), "number"));
    }
    Word decimal_bits(Id t, Node n, const char* message) {
        At at(here_, n);
        const auto d = type(t);
        must(integer(d), "integer literal needs integer type");
        const bool neg = negative(n);
        const auto magnitude = number(neg ? child(n, 0) : n);
        if (neg) {
            must(d.kind == Kind::sint && magnitude <= (Word{1} << (d.arg - 1)), message);
            return (Word{0} - magnitude) & mask(d.arg);
        }
        must(magnitude <= (d.kind == Kind::sint ? mask(d.arg - 1) : mask(d.arg)), message);
        return magnitude;
    }
    std::vector<Id> call(Node n) {
        const auto label = name(child(n, 0));
        if (is(n, "typed-call")) return builtin(label, n, child(n, 2));
        if (is(n, "variant-call")) {
            const auto t = named_type(label);
            const auto d = type(t);
            must(d.kind == Kind::sum, "variant constructor requires sum");
            const auto v = variant(t, child(n, 1));
            same(args(child(n, 2)), d.variants[v]);
            emit(O::ADT_NEW, {t, v});
            return {t};
        }
        const auto operands = child(n, 1);
        if (const auto i = types_.find(label); i != types_.end()) {
            const auto t = i->second;
            const auto d = type(t);
            if (integer(d) && operands.count == 1 && decimal(child(operands, 0))) {
                constant(t, decimal_bits(t, child(operands, 0), "typed literal out of range"));
                return {t};
            }
            auto a = args(operands);
            if (integer(d)) {
                const auto from = one(std::move(a));
                must(integer(type(from)), "integer conversion required");
                emit(O::CONV, {from, t, arith_});
            } else {
                must(d.kind == Kind::record || d.kind == Kind::array, "not a constructor");
                same(a, d.variants[0]);
                emit(O::REC_NEW, {t});
            }
            return {t};
        }
        if (label == "unit") {
            same(args(operands), {});
            const auto t = unit();
            emit(O::REC_NEW, {t});
            return {t};
        }
        if (const auto i = routines_.find(label); i != routines_.end())
            return invoke_routine(i->second, args(operands));
        if (const auto i = intrinsics_.find(label); i != intrinsics_.end()) {
            same(args(operands), i->second.sig.params);
            emit(i->second.op, i->second.operands);
            return i->second.sig.results;
        }
        return builtin(label, n, operands);
    }
    Id binary_op(Node operation, Id left) {
        At at(here_, operation);
        const View op(operation.text);
        const bool bool_logic = left == boolean && (op == "and" || op == "or");
        if (bool_logic) emit(O::ORD, {boolean});
        const auto right = one(expr(child(operation, 0)));
        if (op == "shl" || op == "shr") {
            must(integer(type(left)), "shift needs integer");
            same(right, u32);
            if (op == "shl") emit(O::SHL, {left});
            else emit(O::SHR, {left, type(left).kind == Kind::sint ? 1 : 0});
            return left;
        }
        same(left, right);
        static const std::map<View, Id> compare{{"=", 0}, {"<>", 1}, {"<", 2},
                                               {"<=", 3}, {">", 4}, {">=", 5}};
        if (const auto i = compare.find(op); i != compare.end()) {
            emit(O::CMP, {left, i->second});
            return boolean;
        }
        if (bool_logic) {
            // Eager logic using canonical 0/1 integers.
            emit(O::ORD, {boolean});
            emit(op == "and" ? O::BAND : O::BOR, {i64});
            emit(O::LDI, {i64, 0});
            emit(O::CMP, {i64, 1});
            return boolean;
        }
        if (left == boolean && op == "xor") {
            emit(O::CMP, {boolean, 1});
            return boolean;
        }
        must(integer(type(left)), "integer operand required");
        static const std::map<View, O> arithmetic{{"+", O::ADD}, {"-", O::SUB}, {"*", O::MUL}, {"div", O::DIV}};
        if (const auto i = arithmetic.find(op); i != arithmetic.end()) emit(i->second, {left, arith_});
        else {
            static const std::map<View, O> bitwise{{"mod", O::REM}, {"and", O::BAND}, {"or", O::BOR}, {"xor", O::BXOR}};
            const auto entry = bitwise.find(op);
            must(entry != bitwise.end(), "unknown binary operator");
            emit(entry->second, {left});
        }
        return left;
    }
    std::vector<Id> expr(Node n) {
        At at(here_, n);
        if (is(n, "group")) return expr(child(n, 0));
        if (is(n, "binary")) {
            auto t = one(expr(child(n, 0)));
            for (std::size_t i = 1; i < n.count; ++i) t = binary_op(child(n, i), t);
            return {t};
        }
        if (is(n, "unary")) {
            const View op(n.text);
            const auto operand = child(n, 0);
            if (op == "-" && is(operand, "number")) {
                const auto magnitude = number(operand);
                must(magnitude <= 2147483648ULL, "negative integer literal overflow");
                emit(O::LDI, {i32, -static_cast<std::int64_t>(magnitude)});
                return {i32};
            }
            const auto t = one(expr(operand));
            if (op == "await") return {await_value(t)};
            if (op == "not") {
                if (t == boolean) {
                    emit(O::LDI, {boolean, 0});
                    emit(O::CMP, {boolean, 0});
                } else {
                    must(integer(type(t)), "not requires boolean or integer");
                    emit(O::BNOT, {t});
                }
            } else {
                must(op == "-" && integer(type(t)), "minus expects integer");
                emit(O::NEG, {t, arith_});
            }
            return {t};
        }
        if (is(n, "number")) {
            const auto w = number(n);
            must(w <= 2147483647ULL, "integer literal out of range; use a typed literal");
            emit(O::LDI, {i32, static_cast<std::int64_t>(w)});
            return {i32};
        }
        if (is(n, "boolean")) {
            emit(O::LDI, {boolean, View(n.text) == "true" ? 1 : 0});
            return {boolean};
        }
        if (is_string(n)) return {string_value(literal(n))};
        if (is(n, "call") || is(n, "typed-call") || is(n, "variant-call")) return call(n);
        if (is(n, "designator")) {
            const auto t = projection(designator_base(n), n);
            emit(O::P_LOD, {t});
            return {t};
        }
        const auto label = name(n);
        if (const auto i = constants_.find(label); i != constants_.end()) {
            constant(i->second.type, i->second.bits);
            return {i->second.type};
        }
        if (const auto i = routines_.find(label); i != routines_.end() &&
            !vars_.contains(label) && !globals_.contains(label) && sig(i->second).params.empty())
            return invoke_routine(i->second, {});
        const auto v = var(label);
        must(copy(v.type), "linear value requires move(" + label + ") or clone(" + label + ")");
        load(v);
        return {v.type};
    }
    void bind(const std::vector<std::pair<Variable,bool>>& dest,const std::vector<Id>& actual){
        must(dest.size()==actual.size(),"binding arity mismatch");
        std::set<std::pair<int,Id>> seen;for(auto d:dest)must(seen.emplace(d.first.storage,d.first.slot).second,"duplicate binding destination");
        for(std::size_t i=dest.size();i>0;--i){same(actual[i-1],dest[i-1].first.type);store_value(dest[i-1].first,dest[i-1].second);}
    }
    void merge(std::vector<Id> tails){
        tails.erase(std::remove(tails.begin(),tails.end(),none),tails.end());
        if(tails.empty()){block_=none;return;}auto j=newblock();for(auto b:tails){block_=b;jump(j);}block_=j;
    }
    void sequence(Node list) {
        for (std::size_t i = 0; i < list.count; ++i) statement(child(list, i));
    }
    void discard_expression(Node n) {
        const auto values = expr(n);
        for (auto i = values.rbegin(); i != values.rend(); ++i) discard(*i);
    }
    std::vector<std::pair<Variable, bool>> destinations(Node n) {
        std::vector<std::pair<Variable, bool>> dest;
        for (std::size_t i = 0; i < n.count; ++i) {
            const auto item = child(n, i);
            const bool binding = is(item, "binding");
            const auto v = designator_base(binding ? child(item, 0) : item);
            const View mode = binding ? item.text : "";
            dest.push_back({v, mode == "init" || (mode != "replace" && !copy(v.type))});
        }
        return dest;
    }
    void statement(Node n) {
        At at(here_, n);
        must(block_ != none, "unreachable statement");
        auto part = [&](std::size_t i) { return child(n, i); };
        auto value = [&](std::size_t i) { return one(expr(part(i))); };
        if (is(n, "compound")) {
            sequence(part(0));
        } else if (is(n, "return")) {
            const auto results = m_.signatures[fn().signature].results;
            must((n.count != 0) == !results.empty(),
                 results.empty() ? "procedure return does not accept a value" : "return requires a value");
            if (n.count) same(expr(part(0)), results);
            emit(generator_ ? O::GEN_RET : fn().async ? O::A_RET : O::RET);
        } else if (is(n, "tailcall")) {
            const auto r = routine(name(part(0)));
            must(r.mode == Routine::sync && !fn().async,
                 "tailcall needs synchronous noncapturing target and caller");
            const auto target = sig(r);
            same(args(part(1)), target.params);
            same(target.results, m_.signatures[fn().signature].results);
            emit(O::TAL, {r.id, 0});
        } else if (is(n, "if")) {
            same(value(0), boolean);
            const auto yes = newblock(), no = newblock();
            emit(O::FJP, {no, yes});
            block_ = yes;
            statement(part(1));
            const auto tail = block_;
            block_ = no;
            if (n.count == 3) statement(part(2));
            merge({tail, block_});
        } else if (is(n, "while")) {
            const auto test = newblock(), body = newblock(), done = newblock();
            jump(test);
            block_ = test;
            same(value(0), boolean);
            emit(O::FJP, {done, body});
            block_ = body;
            statement(part(1));
            if (block_ != none) jump(test);
            block_ = done;
        } else if (is(n, "repeat")) {
            const auto body = newblock();
            jump(body);
            block_ = body;
            sequence(part(0));
            must(block_ != none, "unreachable repeat condition");
            same(value(1), boolean);
            const auto done = newblock();
            emit(O::FJP, {body, done});
            block_ = done;
        } else if (is(n, "for")) {
            const auto v = designator_base(part(0));
            must(integer(type(v.type)) && v.storage == Variable::local, "for variable must be local integer");
            same(value(1), v.type);
            store_value(v, false);
            same(value(2), v.type);
            const Variable limit{v.type, slot(v.type)};
            store_value(limit, true);
            const auto test = newblock(), body = newblock(), done = newblock();
            jump(test);
            block_ = test;
            const bool down = View(n.text) == "downto";
            load(v);
            load(limit);
            emit(O::CMP, {v.type, down ? 5 : 3});
            emit(O::FJP, {done, body});
            block_ = body;
            loop_counters_.insert(v.slot);
            statement(part(3));
            loop_counters_.erase(v.slot);
            if (block_ != none) {
                load(v);
                load(limit);
                emit(O::CMP, {v.type, 0});
                const auto step = newblock();
                emit(O::FJP, {step, done});
                block_ = step;
                load(v);
                emit(down ? O::DEC : O::INC, {v.type, 0});
                store_value(v, false);
                jump(test);
            }
            block_ = done;
            load(limit, true);
            discard(limit.type);
        } else if (is(n, "case")) {
            const auto t = value(0);
            const auto d = type(t);
            must(d.kind == Kind::sum, "case requires algebraic sum");
            const auto table = static_cast<Id>(fn().case_tables.size());
            std::vector<Id> targets, tails;
            for (Id i = 0; i < d.variants.size(); ++i) targets.push_back(newblock({{t, i}}));
            fn().case_tables.push_back(targets);
            emit(O::ADT_SWITCH, {t, table});
            std::vector<bool> seen(targets.size());
            for (std::size_t i = 1; i < n.count; ++i) {
                const auto arm = part(i);
                At arm_at(here_, arm);
                const auto v = variant(t, child(arm, 0));
                must(!seen[v], "duplicate case arm");
                seen[v] = true;
                block_ = targets[v];
                emit(O::ADT_UNPACK, {t, v});
                bind(destinations(child(arm, 1)), d.variants[v]);
                statement(child(arm, 2));
                tails.push_back(block_);
            }
            must(std::all_of(seen.begin(), seen.end(), [](bool x) { return x; }), "non-exhaustive case");
            merge(std::move(tails));
        } else if (is(n, "yield")) {
            must(fn().async, "yield outside coroutine");
            if (generator_) {
                must(n.count == 1, "generator yield requires a value");
                const auto gt = generator_type(m_, current_);
                same(value(0), type(gt).variants[0][0]);
            } else must(n.count == 0, "task yield does not accept a value");
            const auto b = newblock(), resume = static_cast<Id>(fn().resumes.size());
            fn().resumes.push_back({none, b});
            emit(generator_ ? O::GEN_YIELD : O::TASK_YIELD, {resume});
            block_ = b;
        } else if (is(n, "raise")) {
            emit(O::RAISE, {value(0)});
        } else if (is(n, "try")) {
            const auto v = designator_base(part(0));
            must(copy(v.type), "exception binding must be Copy");
            const auto handler = newblock({{v.type, none}});
            const auto id = static_cast<Id>(m_.handlers.size());
            m_.handlers.push_back({current_, v.type, handler});
            emit(O::TRY, {id});
            statement(part(1));
            const auto body = block_;
            if (body != none) emit(O::ENDTRY);
            block_ = handler;
            store_value(v, false);
            statement(part(2));
            merge({body, block_});
        } else if (is(n, "defer")) {
            must(type(value(0)).kind == Kind::closure, "defer requires FnOnce");
            emit(O::DEFER, {region_});
        } else if (is(n, "trap")) {
            emit(O::TRAP, {index(part(0))});
        } else if (is(n, "safepoint")) {
            emit(O::SAFEPOINT);
        } else if (is(n, "become")) {
            const auto r = routine(name(part(0)));
            must(r.mode == Routine::actor, "become requires actor behavior");
            same(value(1), sig(r).params[0]);
            constant(r.callable, 0);
            emit(O::ACTOR_BECOME, {r.id});
        } else if (is(n, "slice-set")) {
            const auto v = designator_base(part(0));
            const auto d = type(v.type);
            must(d.kind == Kind::array || d.kind == Kind::buffer, "slice_set requires array or buffer");
            const auto t = d.kind == Kind::array ? d.variants[0][0] : d.arg;
            place(v);
            if (d.kind == Kind::array) {
                emit(O::BRM, {0});
                emit(O::SLICE_MAKE, {t});
            } else emit(O::BUF_BORROW, {1, 0});
            if (const auto ix = value(1); ix != u64) emit(O::CONV, {ix, u64, 0});
            emit(O::R_INDEX, {t, 0});
            same(value(2), t);
            emit(O::RREPL, {t});
            discard(t);
            emit(O::BJOIN);
            emit(O::SLICE_END);
        } else if (is(n, "arithmetic-mode")) {
            const View mode(n.text);
            const auto old = arith_;
            arith_ = mode == "wrapping" ? 1 : mode == "saturating" ? 2 : 0;
            statement(part(0));
            arith_ = old;
        } else if (is(n, "borrow-mut")) {
            const auto target = part(0);
            const auto v = designator_base(target);
            must(v.storage != Variable::local || !loop_counters_.contains(v.slot), "cannot mutate active for counter");
            const auto t = projection(v, target);
            emit(O::BRM, {0});
            same(value(1), t);
            emit(O::RREPL, {t});
            discard(t);
            emit(O::BEND);
        } else if (is(n, "drop") || is(n, "expression-statement")) {
            discard_expression(part(0));
        } else if (is(n, "unpack")) {
            const auto t = value(0);
            const auto d = type(t);
            must(d.kind == Kind::record || d.kind == Kind::array, "unpack requires record or array");
            emit(O::REC_UNPACK, {t});
            bind(destinations(part(1)), d.variants[0]);
        } else if (is(n, "bind")) {
            const auto dest = destinations(part(0));
            bind(dest, expr(part(1)));
        } else if (is(n, "assign")) {
            const auto target = part(0);
            const auto v = designator_base(target);
            const View mode(n.text);
            if (result_var_ && v.storage == Variable::local && v.slot == result_var_->slot) result_used_ = true;
            if (is(target, "designator")) {
                const auto t = projection(v, target);
                same(value(1), t);
                emit(mode == "init" ? O::P_STR : O::P_REPL, {t});
                if (mode != "init") discard(t);
            } else {
                same(value(1), v.type);
                store_value(v, mode == "init" || (mode != "replace" && !copy(v.type)));
            }
        } else fail("unexpected Pascal-P8 statement");
    }

    using Binding = std::pair<std::string, Id>;
    std::vector<Binding> typed_names(Node n) {
        const auto names = child(n, 0);
        const auto t = type_spec(child(n, 1));
        std::vector<Binding> result;
        for (std::size_t i = 0; i < names.count; ++i)
            result.emplace_back(name(child(names, i)), t);
        return result;
    }
    std::vector<Binding> parameters(Node n) {
        std::vector<Binding> result;
        for (std::size_t i = 0; i < n.count; ++i) {
            auto group = typed_names(child(n, i));
            for (auto& binding : group) result.push_back(std::move(binding));
        }
        return result;
    }
    static std::vector<Id> param_types(const std::vector<Binding>& a){std::vector<Id> out;for(auto& x:a)out.push_back(x.second);return out;}
    bool default_init(Variable v){
        auto t=type(v.type);
        if(t.kind==Kind::set64)emit(O::S_NEW,{v.type});
        else if(scalar(t)||t.kind==Kind::enumeration||t.kind==Kind::character)constant(v.type,0);
        else return false;
        store_value(v,true);return true;
    }
    void locals(Node n) {
        for (std::size_t i = 0; i < n.count; ++i) {
            const auto local = child(n, i);
            At at(here_, local);
            const auto bindings = typed_names(child(local, 0));
            must(local.count == 1 || bindings.size() == 1, "initializer requires one variable");
            for (const auto& [label, t] : bindings) {
                const Variable v{t, slot(t)};
                declare(label, v);
                const auto initialized = default_init(v);
                if (local.count == 2) {
                    same(one(expr(child(local, 1))), t);
                    store_value(v, !initialized);
                }
            }
        }
    }
    void body(Node n, const std::vector<Binding>& params, const std::vector<Binding>& captures,
              const std::string& label = {}) {
        At at(here_, n);
        vars_.clear();
        for (Id i = 0; i < params.size(); ++i) declare(params[i].first, {params[i].second, i});
        for (Id i = 0; i < captures.size(); ++i)
            declare(captures[i].first, {captures[i].second, i, Variable::capture});
        block_ = newblock();
        result_var_.reset();
        result_used_ = false;
        const auto results = m_.signatures[fn().signature].results;
        if (!label.empty() && !results.empty()) {
            const Variable v{results[0], slot(results[0])};
            result_var_ = v;
            declare("result", v);
            if (label != "result") declare(label, v);
            default_init(v);
        }
        locals(child(n, 0));
        statement(child(n, 1));
        if (block_ == none) return;
        const auto compound = child(n, 1);
        At ending(here_, SourceSpan{compound.end - 3, compound.end});
        if (results.empty()) emit(O::RET);
        else if (result_var_ && result_used_) {
            load(*result_var_, !copy(result_var_->type));
            emit(generator_ ? O::GEN_RET : fn().async ? O::A_RET : O::RET);
        } else if (fn().async && !generator_ && results == std::vector<Id>{unit()}) {
            emit(O::REC_NEW, {results[0]});
            emit(O::A_RET);
        } else fail("routine may finish without return");
    }
    void routine_decl(Node n) {
        const View modifier(n.text);
        auto mode = modifier == "async" ? Routine::async : modifier == "generator" ? Routine::generator :
                    modifier == "actor" ? Routine::actor : modifier == "native" ? Routine::native : Routine::sync;
        const auto label = name(child(n, 0));
        must((!routines_.contains(label) || forward_.contains(label)) && !intrinsics_.contains(label) &&
             !types_.contains(label) && !constants_.contains(label) && !globals_.contains(label),
             "duplicate/conflicting routine");
        const auto params = parameters(child(n, 1));
        std::vector<Id> results;
        std::size_t next = 2;
        const bool procedure = is(n, "procedure");
        if (!procedure) results.push_back(type_spec(child(child(n, next++), 0)));
        else if (mode == Routine::async || mode == Routine::actor) results.push_back(unit());
        Id yielded = none;
        if (next < n.count && is(child(n, next), "yields")) {
            must(mode == Routine::generator && !procedure, "only generator functions can declare a yielded type");
            yielded = type_spec(child(child(n, next++), 0));
        }
        std::vector<Binding> captures;
        Kind ck = Kind::closure;
        if (next < n.count && is(child(n, next), "captures")) {
            const auto capture = child(n, next++);
            must(mode == Routine::sync, "captures require synchronous function");
            mode = Routine::closure;
            const View capture_mode(capture.text);
            if (capture_mode == "shared") ck = Kind::closure_shared;
            else if (capture_mode == "mut") ck = Kind::closure_mut;
            captures = parameters(child(capture, 0));
        }

        const auto sid = signature({param_types(params), results});
        if (mode == Routine::native) {
            must(!forward_.contains(label), "native import cannot define a forward routine");
            must(m_.imports.size() < max_items, "native import budget exceeded");
            for (const auto& p : params) must(scalar(type(p.second)), "native parameter must be scalar");
            for (const auto t : results) must(native_result_type(type(t)), "native result must be scalar or explicit capability");
            feature(1024);
            const auto id = static_cast<Id>(m_.imports.size());
            m_.imports.push_back(sid);
            routines_[label] = {id, mode, none};
            return;
        }

        const auto implementation = child(n, next);
        const bool forward = is(implementation, "forward");
        const auto prev = routines_.find(label);
        if (prev != routines_.end()) {
            must(forward_.contains(label) && mode == Routine::sync && prev->second.mode == mode &&
                 m_.functions[prev->second.id].signature == sid, "forward signature mismatch");
            must(!forward, "duplicate forward declaration");
            current_ = prev->second.id;
            forward_.erase(label);
        } else {
            must(m_.functions.size() < max_items, "routine budget exceeded");
            current_ = static_cast<Id>(m_.functions.size());
            Function f;
            f.signature = sid;
            f.captures = param_types(captures);
            f.async = mode == Routine::async || mode == Routine::actor || mode == Routine::generator;
            if (f.async) feature(8);
            m_.functions.push_back(std::move(f));
            Id callable = none;
            if (mode == Routine::closure) callable = unary(ck, current_);
            else if (mode == Routine::generator) callable = intern({Kind::generator, current_, {{yielded}}});
            else if (mode == Routine::actor) {
                must(params.size() == 2 && type(params[1].second).kind == Kind::mailbox &&
                     results == std::vector<Id>{unit()}, "actor signature must be state, mailbox<T> -> unit");
                callable = unary(Kind::behavior, current_);
            }
            routines_[label] = {current_, mode, callable};
            if (forward) {
                must(mode == Routine::sync, "only synchronous noncapturing forward declarations supported");
                forward_.insert(label);
                return;
            }
        }
        generator_ = mode == Routine::generator;
        body(implementation, params, captures, procedure ? std::string{} : label);
        generator_ = false;
    }
    void witness_decl(Node n) {
        const auto label = name(child(n, 0));
        must(!witnesses_.contains(label), "duplicate witness");
        const auto method_names = child(n, 1);
        std::vector<Id> methods;
        Id signature_id = none;
        for (std::size_t i = 0; i < method_names.count; ++i) {
            const auto r = routine(name(child(method_names, i)));
            must(r.mode == Routine::sync, "witness method must be synchronous and noncapturing");
            const auto s = m_.functions[r.id].signature;
            must(signature_id == none || signature_id == s, "witness method signature mismatch");
            signature_id = s;
            methods.push_back(r.id);
        }
        must(signature_id != none && !m_.signatures[signature_id].params.empty(), "witness needs receiver");
        must(m_.witnesses.size() < max_items, "witness budget exceeded");
        feature(16384);
        witnesses_[label] = static_cast<Id>(m_.witnesses.size());
        m_.witnesses.push_back({signature_id, std::move(methods)});
    }
    void intrinsic_decl(Node n) {
        const auto label = name(child(n, 0));
        must(!intrinsics_.contains(label) && !routines_.contains(label), "duplicate intrinsic");
        const auto params = parameters(child(n, 1));
        Signature sig{param_types(params), {}};
        const auto results = child(n, 2);
        for (std::size_t i = 0; i < results.count; ++i) sig.results.push_back(type_spec(child(results, i)));
        const auto op = literal(child(n, 3));
        const auto arguments = child(n, 4);
        constexpr View host_prefix = "host.";
        if (View(op).starts_with(host_prefix)) {
            const auto* host = lookup_host_intrinsic(View(op).substr(host_prefix.size()));
            must(host != nullptr, "unknown host intrinsic '" + op + "'");
            must(arguments.count == 0, "host intrinsic takes no opcode immediates");
            const std::vector<Id> expected = host->parameter == none ?
                std::vector<Id>{} : std::vector<Id>{host->parameter};
            must(sig.params == expected && sig.results == std::vector<Id>{host->result},
                 "host intrinsic signature mismatch for '" + op + "'");
            intrinsics_[label] = {std::move(sig), O::CAL_HOST, {static_cast<Id>(host->id)}, here_};
            return;
        }
        const OpcodeInfo* info = nullptr;
        for (const auto& entry : isa) if (entry.name == op) info = &entry;
        must(info && !info->terminator, "intrinsic requires nonterminating P8 opcode");
        // Intrinsics expose ordinary typed values only.
        static const std::set<O> allowed{O::S_NEW,O::S_ADD,O::S_REMOVE,O::S_MEM,O::S_UNION,O::S_INTERSECT,O::S_DIFF,O::S_SUBSET,O::S_RANGE,
           O::ORD,O::CHR,O::CLONE,O::RC_NEW,O::ARC_NEW,O::GC_NEW,O::CELL_NEW,O::PIN_NEW,O::PIN_INTO,O::PROC_PIPE,O::PROC_TERMINATE,
           O::EVENT_WAIT,O::PROC_SPAWN,O::PROC_WAIT,O::FENCE,O::TASK_ID,O::ACTOR_TRY_TELL,O::ACTOR_TELL,O::ACTOR_RECV,
           O::SESSION_ADVANCE,O::OFFER_CANCEL,O::SELECT_NEW,O::SELECT_AWAIT,O::CMD_BIND,O::RX_FIND,O::RX_ISMATCH};
        must(allowed.contains(info->code), "opcode not exposed through value intrinsic");
        std::vector<std::int64_t> operands;
        for (std::size_t i = 0; i < arguments.count; ++i) {
            const auto operand = child(arguments, i);
            operands.push_back(is(operand, "number") ? index(operand) : type_spec(operand));
        }
        must(operands.size() == operand_count(*info), "intrinsic immediate arity mismatch");
        intrinsics_[label] = {std::move(sig), info->code, std::move(operands), here_};
    }
    void const_decl(Node n) {
        const auto label = name(child(n, 0));
        must(!constants_.contains(label) && !types_.contains(label) && !routines_.contains(label) &&
             !intrinsics_.contains(label) && !globals_.contains(label), "duplicate/conflicting constant");
        const bool explicit_type = n.count == 3;
        Id t = explicit_type ? type_spec(child(child(n, 1), 0)) : i32;
        const auto value = child(n, n.count - 1);
        Word bits;
        if (is(value, "boolean")) {
            if (explicit_type) same(t, boolean);
            t = boolean;
            bits = View(value.text) == "true" ? 1 : 0;
        } else if (is_string(value)) {
            if (explicit_type) same(t, text_type());
            t = text_type();
            must(m_.texts.size() < max_items, "text pool limit");
            bits = m_.texts.size();
            m_.texts.push_back(literal(value));
        } else bits = decimal_bits(t, value, "constant out of range");
        constants_[label] = {t, bits};
    }
    void global_decl(Node n) {
        const auto label = name(child(n, 0));
        must(!globals_.contains(label) && !types_.contains(label) && !routines_.contains(label) &&
             !intrinsics_.contains(label) && !constants_.contains(label), "duplicate/conflicting storage name");
        const auto t = type_spec(child(n, 1));
        const auto d = type(t);
        must(scalar(d) || d.kind == Kind::atomic, "global storage profile requires scalar or atomic");
        const auto scalar_t = d.kind == Kind::atomic ? d.arg : t;
        Word w = 0;
        if (n.count == 3) {
            const auto value = child(n, 2);
            if (is(value, "boolean")) {
                same(scalar_t, boolean);
                w = View(value.text) == "true" ? 1 : 0;
            } else w = decimal_bits(scalar_t, value, "initializer out of range");
        }
        const auto init = constant_id(t, w);
        const View mode(n.text);
        const auto storage = mode == "global" ? Variable::global : mode == "threadvar" ? Variable::tls : Variable::task;
        auto& table = storage == Variable::global ? m_.globals : storage == Variable::tls ? m_.tls : m_.tasklocals;
        must(table.size() < max_items, "storage budget exceeded");
        globals_[label] = {t, static_cast<Id>(table.size()), storage};
        table.push_back({t, init});
        if (storage != Variable::global) feature(8);
    }
    void declaration(Node n) {
        At at(here_, n);
        if (is(n, "type-declaration")) type_decl(n);
        else if (is(n, "constant")) const_decl(n);
        else if (is(n, "storage")) global_decl(n);
        else if (is(n, "function") || is(n, "procedure")) routine_decl(n);
        else if (is(n, "intrinsic")) intrinsic_decl(n);
        else if (is(n, "witness")) witness_decl(n);
        else fail("unexpected Pascal-P8 declaration");
    }

public:
    explicit Lowerer(sh_context* ctx) : ctx_(ctx) {
        std::size_t size = 0;
        const auto* source = sh_source(ctx_, &size);
        for (std::size_t i = 0; source && i < size; ++i)
            if (source[i] == '\n') line_starts_.push_back(i + 1);
    }
    p8ir::Module run() {
        const auto root = get(sh_root(ctx_, SH_AST));
        At whole(here_, root);
        try {
            must(is(root, "program"), "expected Pascal-P8 syntax artifact");
            const bool async = View(root.text) == "async";
            std::vector<Id> results;
            if (root.count == 4) results.push_back(type_spec(child(child(root, 1), 0)));
            else if (async) results.push_back(unit());
            const auto declarations = child(root, root.count - 2);
            for (std::size_t i = 0; i < declarations.count; ++i) declaration(child(declarations, i));
            must(forward_.empty(), "unresolved forward declaration");

            must(m_.functions.size() < max_items, "routine budget exceeded");
            current_ = static_cast<Id>(m_.functions.size());
            m_.entry = current_;
            Function entry;
            entry.signature = signature({{}, results});
            entry.async = async;
            if (async) feature(8);
            m_.functions.push_back(std::move(entry));
            body(child(root, root.count - 1), {}, {});

            // Materialize contracts for the verifier even for unused intrinsics.
            for (const auto& [label, intrinsic] : intrinsics_) {
                At at(here_, intrinsic.source);
                must(m_.functions.size() < max_items, "routine budget exceeded");
                current_ = static_cast<Id>(m_.functions.size());
                Function wrapper;
                wrapper.signature = signature(intrinsic.sig);
                m_.functions.push_back(std::move(wrapper));
                block_ = newblock();
                for (Id k = 0; k < intrinsic.sig.params.size(); ++k)
                    emit(copy(intrinsic.sig.params[k]) ? O::LOD : O::TAK, {0, k});
                if (intrinsic.op == O::FENCE && !intrinsic.operands.empty() && intrinsic.operands[0]) feature(8192);
                emit(intrinsic.op, intrinsic.operands);
                emit(O::RET);
                (void)label;
            }
            return std::move(ir_).finish(std::move(m_));
        } catch (const Diagnostic&) {
            throw;
        } catch (const Error& e) {
            fail(e.what());
        }
    }
};

} // namespace

p8ir::Module lower(sh_context* ctx) {
    return Lowerer(ctx).run();
}

} // namespace pascalp8::detail
