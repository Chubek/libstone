#pragma once
#include "isa.hpp"
#include <algorithm>
#include <bit>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace p8code {
using Id = std::uint32_t;
using Word = std::uint64_t;
inline constexpr Id none = std::numeric_limits<Id>::max();
inline constexpr Id boolean = 0, i8 = 1, u8 = 2, i16 = 3, u16 = 4,
                     i32 = 5, u32 = 6, i64 = 7, u64 = 8;
inline constexpr std::size_t max_items = 4096, max_code = 65536, max_bytes = 16u<<20,
                             max_stack = 1024, max_type_depth = 64;
struct Error : std::runtime_error { using std::runtime_error::runtime_error; };
inline void require(bool yes, std::string_view message) {
    if (!yes) throw Error(std::string(message));
}
template<class T> const T& at(const std::vector<T>& v, std::uint64_t i) {
    require(i < v.size(), "index outside descriptor"); return v[static_cast<std::size_t>(i)];
}
enum class Kind : std::uint8_t { boolean, sint, uint, own, record, sum, closure, builder, buffer, closure_shared, closure_mut, future, tx, rx, set64 };
struct Type {
    Kind kind{};
    Id arg = 0; // bit width, owning pointee, or closure function
    std::vector<std::vector<Id>> variants; // record has one field list
    bool operator==(const Type&) const = default;
};
inline std::vector<Type> builtin_types() {
    return {{Kind::boolean,1,{}},{Kind::sint,8,{}},{Kind::uint,8,{}},
            {Kind::sint,16,{}},{Kind::uint,16,{}},{Kind::sint,32,{}},
            {Kind::uint,32,{}},{Kind::sint,64,{}},{Kind::uint,64,{}}};
}
struct StackType { Id type = none, variant = none; bool operator==(const StackType&) const = default; };
struct Constant { Id type; Word bits; bool operator==(const Constant&) const = default; };
struct Instruction {
    Opcode op{};
    std::vector<std::int64_t> args;
    bool operator==(const Instruction&) const = default;
};
struct Block {
    std::vector<StackType> input;
    std::vector<Instruction> code;
    bool operator==(const Block&) const = default;
};
struct Signature {
    std::vector<Id> params, results;
    bool operator==(const Signature&) const = default;
};
struct Resume { Id pending=none, ready=none; bool operator==(const Resume&) const = default; };
struct Function {
    Id signature = 0;
    std::vector<Id> captures, locals; // params, captures, then locals form the frame
    std::vector<Block> blocks;
    std::vector<std::vector<Id>> case_tables;
    bool async=false;
    std::vector<Resume> resumes;
    bool operator==(const Function&) const = default;
};
struct Module {
    std::uint64_t required = 1, optional = 0;
    std::vector<Type> types = builtin_types();
    std::vector<Constant> constants;
    std::vector<Signature> signatures;
    std::vector<Function> functions;
    Id entry = 0;
    bool operator==(const Module&) const = default;
};
inline bool closure_kind(Kind k) {return k==Kind::closure||k==Kind::closure_shared||k==Kind::closure_mut;}
inline Kind closure_mode(Id n) {require(n<=2,"invalid closure kind");return n==0?Kind::closure_shared:n==1?Kind::closure_mut:Kind::closure;}
inline bool scalar(const Type& t) {
    return t.kind == Kind::boolean || t.kind == Kind::sint || t.kind == Kind::uint;
}
inline bool copy_type(const Type& t) {return scalar(t)||t.kind==Kind::set64;}
inline bool integer(const Type& t) { return t.kind == Kind::sint || t.kind == Kind::uint; }
inline Word mask(unsigned w) { require(w>0&&w<=64,"invalid bit width"); return w==64 ? ~Word{0} : (Word{1}<<w)-1; }
inline bool fits(const Type& t, std::int64_t v) {
    if (t.kind == Kind::boolean) return v==0 || v==1;
    if (t.kind == Kind::uint) return v>=0 && static_cast<Word>(v)<=mask(t.arg);
    if (t.kind != Kind::sint) return false;
    if (t.arg==64) return true;
    const auto lim = std::int64_t{1}<<(t.arg-1);
    return v>=-lim && v<lim;
}
inline Id arg(const Instruction& i, std::size_t n) {
    auto x = at(i.args,n);
    require(x>=0 && static_cast<Word>(x)<none,"expected unsigned descriptor operand");
    return static_cast<Id>(x);
}
inline std::size_t operand_count(const OpcodeInfo& i) {
    return i.operands.empty()?0:1+std::count(i.operands.begin(),i.operands.end(),',');
}
inline Id find_type(const Module& m, Kind k, Id a) {
    for(Id i=0;i<m.types.size();++i)
        if(m.types[i].kind==k && m.types[i].arg==a) return i;
    throw Error("required constructed type is undeclared");
}
inline std::vector<Id> frame_types(const Module& m,const Function& f) {
    auto r=at(m.signatures,f.signature).params;
    r.insert(r.end(),f.captures.begin(),f.captures.end());
    r.insert(r.end(),f.locals.begin(),f.locals.end());
    return r;
}
inline Id unique_sum(const Module& m,const std::vector<std::vector<Id>>& v) {
    Id result=none;
    for(Id i=0;i<m.types.size();++i)if(m.types[i].kind==Kind::sum&&m.types[i].variants==v) {
        require(result==none,"ambiguous channel status sum");result=i;
    }
    require(result!=none,"channel status sum not declared");return result;
}
inline Id send_status(const Module& m,Id t){return unique_sum(m,{{},{t},{t}});}
inline Id recv_status(const Module& m,Id t){return unique_sum(m,{{t},{},{}});}
inline bool channel_payload(const Module& m,Id root) {
    // Until the mobile-name profile is implemented, exclude all endpoints and
    // opaque executable captures from payload graphs; this also excludes queue cycles.
    std::vector<bool> seen(m.types.size());std::vector<Id> todo{root};
    while(!todo.empty()){
        auto x=todo.back();todo.pop_back();if(seen[x])continue;seen[x]=true;
        const auto& t=m.types[x];
        if(copy_type(t))continue;
        if(t.kind==Kind::own||t.kind==Kind::buffer||t.kind==Kind::builder)todo.push_back(t.arg);
        else if(t.kind==Kind::record||t.kind==Kind::sum)
            for(const auto& v:t.variants)for(auto y:v)todo.push_back(y);
        else return false;
    }
    return true;
}
inline Id unit_type(const Module& m) {
    Id result=none;
    for(Id i=0;i<m.types.size();++i)if(m.types[i].kind==Kind::record&&m.types[i].variants==std::vector<std::vector<Id>>{{}}) {
        require(result==none,"ambiguous unit record");result=i;
    }
    require(result!=none,"unit record not declared");return result;
}
struct FrameLayout {
    std::vector<Id> types, region;
    std::vector<std::vector<Id>> allocation;
    std::size_t lexical_count=0;
};
inline FrameLayout layout(const Module& m,const Function& f) {
    FrameLayout r;
    r.types=frame_types(m,f);r.lexical_count=r.types.size();
    r.region.resize(r.lexical_count,0);
    for(const auto& b:f.blocks) {
        std::vector<Id> ids(b.code.size(),none);
        for(std::size_t k=0;k<b.code.size();++k)if(b.code[k].op==Opcode::ALLOCA) {
            require(r.types.size()<max_stack,"frame allocation site limit");
            const auto& i=b.code[k];auto t=arg(i,0),reg=arg(i,1);
            require(reg!=0,"ALLOCA requires explicit region");at(m.types,t);
            ids[k]=static_cast<Id>(r.types.size());r.types.push_back(t);r.region.push_back(reg);
        }
        r.allocation.push_back(std::move(ids));
    }
    return r;
}
inline void validate_catalogue(const Module& m) {
    require((m.required&1)!=0 && ((m.required|m.optional)&~Word{0xffff})==0
        && !(m.required&m.optional),"invalid feature masks");
    for(auto p:profiles) if(m.required&p.bit)
        require((m.required&p.dependencies)==p.dependencies,"missing profile dependency");
    require(m.types.size()>=9 && m.types.size()<=max_items,"invalid type count");
    auto builtin=builtin_types();
    require(std::equal(builtin.begin(),builtin.end(),m.types.begin()),"builtin type IDs changed");
    require(m.constants.size()<=max_items && m.signatures.size()<=max_items &&
            !m.functions.empty() && m.functions.size()<=max_items,"module descriptor limit");
    require(m.entry<m.functions.size(),"invalid entry function");
    for(Id i=9;i<m.types.size();++i) {
        const auto& t=m.types[i];
        if(t.kind==Kind::set64) {
            require(t.arg==u8&&t.variants.empty(),"set64 must use u8 ordinals");
            for(Id j=9;j<i;++j) require(!(m.types[j]==t),"duplicate set64");
        } else if(t.kind==Kind::own || closure_kind(t.kind) || t.kind==Kind::builder || t.kind==Kind::buffer || t.kind==Kind::future || t.kind==Kind::tx || t.kind==Kind::rx) {
            require(t.variants.empty(),"indirection type payload");
            if(!closure_kind(t.kind)) { at(m.types,t.arg); require(m.required&2,"ownership profile required"); if(t.kind==Kind::future)require(m.required&8,"async profile required");if(t.kind==Kind::tx||t.kind==Kind::rx)require(m.required&16,"CSP profile required"); }
            else { require(!at(m.functions,t.arg).async,"closure cannot target async body"); require(m.required&4,"higher-order profile required"); }
            for(Id j=9;j<i;++j) {
                require(!(m.types[j]==t),"duplicate constructed type");
                require(!(closure_kind(t.kind)&&closure_kind(m.types[j].kind)&&m.types[j].arg==t.arg),"function has conflicting closure kinds");
            }
        } else {
            require(t.kind==Kind::record || t.kind==Kind::sum,"invalid custom type");
            require(t.arg==0 && !t.variants.empty() && t.variants.size()<=max_items &&
                    (t.kind!=Kind::record || t.variants.size()==1),"invalid aggregate descriptor");
            for(const auto& v:t.variants) {
                require(v.size()<=max_items,"aggregate arity limit");
                for(auto x:v) at(m.types,x);
            }
        }
    }
    // Reject inline cycles (indirection through own/closure breaks the layout cycle).
    std::vector<unsigned> heights(m.types.size()), active(m.types.size());
    auto depth=[&](auto&& self,Id x,unsigned nesting)->unsigned {
        require(nesting<=max_type_depth,"inline type depth limit");
        if(heights[x]) { require(heights[x]+nesting-1<=max_type_depth,"inline type depth limit"); return heights[x]; }
        require(!active[x],"infinite inline recursive type");
        active[x]=1; unsigned h=1;
        const auto& t=m.types[x];
        for(const auto& v:t.variants) for(auto y:v) h=std::max(h,1+self(self,y,nesting+1));
        active[x]=0; return heights[x]=h;
    };
    for(Id x=0;x<m.types.size();++x) depth(depth,x,1);
    for(auto c:m.constants) {
        const auto& t=at(m.types,c.type);
        require(scalar(t) && (c.bits&~mask(t.arg))==0,"invalid scalar constant");
    }
    auto types=[&](const std::vector<Id>& v) {
        require(v.size()<=max_stack,"type vector limit");
        for(auto x:v) at(m.types,x);
    };
    for(const auto& s:m.signatures) {types(s.params); types(s.results);}
    std::size_t count=0, blocks=0;
    for(const auto& f:m.functions) {
        const auto& sg=at(m.signatures,f.signature); types(f.captures); types(f.locals);
        if(f.async) {
            require((m.required&8)&&f.captures.empty()&&sg.results.size()==1,"async body needs profile, one result, no captures");
            require(f.resumes.size()<=max_items,"resume table limit");
            for(auto r:f.resumes) {
                at(f.blocks,r.ready);
                if(r.pending!=none) {
                    const auto slots=frame_types(m,f);require(r.pending>=sg.params.size()&&at(m.types,at(slots,r.pending)).kind==Kind::future,"pending field must be future local");
                }
            }
        } else require(f.resumes.empty(),"resume metadata outside async body");
        require(frame_types(m,f).size()<=max_stack,"frame limit");
        require(f.captures.empty() || (m.required&4),"captures need higher-order profile");
        require(!f.blocks.empty() && f.blocks.size()<=max_items &&
                f.case_tables.size()<=max_items,"block/table limit");
        blocks+=f.blocks.size(); require(blocks<=max_code,"module block limit");
        require(f.blocks[0].input.empty(),"entry block stack must be empty");
        for(const auto& tab:f.case_tables) {
            require(!tab.empty()&&tab.size()<=max_items,"case table limit");
            for(auto b:tab) at(f.blocks,b);
        }
        for(const auto& b:f.blocks) {
            require(b.input.size()<=max_stack && !b.code.empty()&&b.code.size()<=max_code,"block size limit");
            for(auto s:b.input) {
                const auto& t=at(m.types,s.type);
                if(s.variant!=none) require(t.kind==Kind::sum && s.variant<t.variants.size(),"bad variant refinement");
            }
            count+=b.code.size(); require(count<=max_code,"module instruction limit");
            for(std::size_t j=0;j<b.code.size();++j) {
                const auto& i=b.code[j]; auto info=lookup(i.op);
                require(info!=nullptr,"reserved/unknown opcode");
                require((m.required&info->requires_mask)==info->requires_mask,"opcode feature missing");
                require(i.args.size()==operand_count(*info),"bad operand count");
                auto fields=info->operands;
                for(auto v:i.args) {
                    const auto comma=fields.find(',');
                    const auto kind=fields.substr(0,comma);
                    if(kind!="integer_immediate") require(v>=0 && static_cast<Word>(v)<none,"invalid unsigned operand");
                    if(comma!=std::string_view::npos) fields.remove_prefix(comma+1);
                }
                require(info->terminator==(j+1==b.code.size()),"terminator must end block");
            }
        }
    }
    require(m.functions[m.entry].captures.empty(),"entry cannot have captures");
}
} // namespace p8code
