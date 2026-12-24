#pragma once
#include "firestone/libtype/Imperative.hpp"
#include <cstdint>
#include <functional>
#include <iosfwd>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace sequentir {
enum class Usage { unrestricted, affine, linear };
struct Type {
    firestone::type::Type storage = firestone::type::Type::atomic(firestone::type::Atomic::integer(32));
    Usage usage = Usage::unrestricted;
    static Type parse(const std::string&);
    std::string str() const;
    bool boolean() const;
    bool operator==(const Type& b) const { return storage == b.storage && usage == b.usage; }
    bool operator!=(const Type& b) const { return !(*this == b); }
};
struct Binding { std::string name; Type type; };
struct Operand {
    std::string text;
    bool literal() const;
    Type literal_type() const;
    std::uint32_t number() const;
};
// A normalized cut connects a primitive/call producer to a binding consumer.
struct Cut { std::string op; std::vector<Operand> args; Binding into; };
struct Edge { std::string target; std::vector<Operand> args; };
struct Transfer {
    enum class Kind { ret, jump, branch } kind = Kind::ret;
    Operand value;
    Edge yes, no;
};
struct Join { std::string name; std::vector<Binding> params; std::vector<Cut> cuts; Transfer exit; };
struct Function { std::string name; Type result; std::vector<Join> joins; };
struct External {
    std::string name, c_symbol, python_module, python_symbol;
    std::vector<Type> args;
    Type result;
};
struct Program { std::vector<External> externals; std::vector<Function> functions; };
struct Error : std::runtime_error { using std::runtime_error::runtime_error; };
Program deserialize(std::istream&);
Program parse(const std::string&);
std::string serialize(const Program&);
class TypeOracle {
public:
    virtual ~TypeOracle()=default;
    virtual void compatible(const Type&,const Type&)=0;
    virtual void primitive(const std::string&,const std::vector<Type>&,const Type&)=0;
};
void verify(const Program&);
void verify_with(const Program&,TypeOracle&);
bool effectful(const Cut&);
struct Facts {
    std::size_t functions=0, joins=0, cuts=0, edges=0, linear=0, affine=0, effects=0;
    std::map<std::string,std::size_t> uses;
    std::string json() const;
};
Facts analyze(const Program&);
using Analysis = std::function<std::string(const Program&)>;
using Rewrite = std::function<bool(Program&)>;
bool rewrite(Program&, const Rewrite&);
bool fold_constants(Program&);
std::uint32_t evaluate(const Program&, const std::string&, const std::vector<std::uint32_t>&,
                       std::size_t fuel=1000000,
                       const std::function<std::uint32_t(const External&,const std::vector<std::uint32_t>&)>& foreign={});
struct MemoryLayout { std::size_t size, alignment; };
MemoryLayout layout(const Type&);
class Memory {
    std::map<std::uint64_t,std::vector<unsigned char>> regions_;
    std::uint64_t next_=1;
    std::size_t limit_, used_=0;
public:
    explicit Memory(std::size_t limit=16*1024*1024):limit_(limit){}
    std::uint64_t allocate(std::size_t);
    void release(std::uint64_t);
    void write(std::uint64_t,std::size_t,const std::vector<unsigned char>&);
    std::vector<unsigned char> read(std::uint64_t,std::size_t,std::size_t) const;
    std::size_t used() const { return used_; }
};
struct ScheduledJoin {
    std::vector<std::size_t> order;
    std::vector<std::string> selected;
    std::map<std::string,std::size_t> slots;
    std::size_t slot_count=0;
};
using Schedule = std::map<std::string,std::map<std::string,ScheduledJoin>>;
class Target {
public:
    virtual ~Target()=default;
    virtual std::string name() const=0;
    virtual unsigned latency(const Cut&) const=0;
    virtual std::string select(const Cut&) const=0;
};
class Backend {
public:
    virtual ~Backend()=default;
    virtual void select(const Program&,const Target&,Schedule&) const;
    virtual void allocate(const Program&,Schedule&) const;
    virtual void schedule(const Program&,const Target&,Schedule&) const {}
    virtual std::string emit(const Program&,const Target&,const Schedule&) const=0;
};
Schedule schedule(const Program&,const Target&);
void verify_schedule(const Program&,const Schedule&);
std::string compile(const Program&,const Target&,const Backend&);
std::unique_ptr<Target> target(const std::string&);
std::unique_ptr<Backend> backend(const std::string&);
class Registry {
    std::map<std::string,Analysis> analyses_;
    std::map<std::string,Rewrite> rewrites_;
    std::map<std::string,std::shared_ptr<Target>> targets_;
    std::map<std::string,std::shared_ptr<Backend>> backends_;
public:
    void analysis(std::string,Analysis);
    void transformation(std::string,Rewrite);
    void add_target(std::shared_ptr<Target>);
    void add_backend(std::string,std::shared_ptr<Backend>);
    std::string analyze(const std::string&,const Program&) const;
    bool transform(const std::string&,Program&) const;
    std::string compile(const std::string&,const std::string&,const Program&) const;
};
}
