#include <archcompute/compute.hpp>
#include <Grafitt.hpp>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <set>
#include <sstream>
#include <stdexcept>
namespace archcompute {
namespace {
[[noreturn]] void fail(const std::string& s){throw std::invalid_argument(s);}
bool ident(std::string_view s){
    if(s.empty()||s.size()>127)return false;
    for(char c:s)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='.'||c=='-'||c==':'))return false;
    return true;
}
std::uint64_t number(std::string_view s){
    std::uint64_t n;auto r=std::from_chars(s.data(),s.data()+s.size(),n);
    if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size())fail("invalid unsigned integer: "+std::string(s));
    return n;
}
double real(std::string_view s){
    std::istringstream in{std::string(s)};in.imbue(std::locale::classic());
    double x{};char extra;if(!(in>>x)||(in>>extra)||!std::isfinite(x))fail("invalid real: "+std::string(s));return x;
}
Type parse_type(std::string_view t){if(t=="u32")return AC_U32;if(t=="f32")return AC_F32;fail("unknown type");}
Op parse_op(std::string_view s){for(int i=1;i<=9;++i)if(op_name(static_cast<Op>(i))==s)return static_cast<Op>(i);fail("unknown operation: "+std::string(s));}
std::vector<std::vector<std::string>> lines(std::string_view source){
    if(source.size()>1u<<20)fail("source size limit");
    std::vector<std::vector<std::string>> out;
    std::istringstream in{std::string(source)};std::string line,token;
    while(std::getline(in,line)){
        if(auto p=line.find('#');p!=std::string::npos)line.resize(p);
        std::istringstream row(line);std::vector<std::string> tokens;
        while(row>>token){if(token.size()>127||tokens.size()>=32)fail("token limit");tokens.push_back(token);}
        if(!tokens.empty()){if(out.size()>=8192)fail("line limit");out.push_back(std::move(tokens));}
    }return out;
}
constexpr const char* kinds[]={"","cpu","gpu","npu","fpga","dsp","asic","dpu","mcu","remote","virtual","other"};
constexpr const char* accesses[]={"","runtime","native","user-driver","kernel-driver","remote","simulated"};
template<std::size_t N> int enum_index(const char*const(&names)[N],std::string_view s){
    for(std::size_t i=1;i<N;++i)if(names[i]==s)return static_cast<int>(i);
    fail("unknown resource class: "+std::string(s));
}
}
std::string op_name(Op o){
    constexpr const char* names[]={"input","add","sub","mul","and","or","xor","min","max","sum"};
    if(o<AC_INPUT||o>AC_SUM)fail("invalid op");
    return names[o];
}
std::string type_name(Type t){switch(t){case AC_U32:return "u32";case AC_F32:return "f32";default:fail("invalid type");}}
bool valid_operation(Type t,Op o) noexcept {
    return o>=AC_ADD&&o<=AC_SUM&&((t==AC_U32&&(integer_ops&AC_OP_BIT(o)))||(t==AC_F32&&(float_ops&AC_OP_BIT(o))));
}
void validate_resource(const Resource& r){
    if(!ident(r.id)||!ident(r.domain)||r.label.size()>512||r.kind<AC_CPU||r.kind>AC_OTHER||r.access<AC_RUNTIME||r.access>AC_SIMULATED||
        !r.type_mask||(r.type_mask&~(AC_TYPE_BIT(AC_U32)|AC_TYPE_BIT(AC_F32)))||!r.op_mask||(r.op_mask&~integer_ops)||
        !r.max_words||r.max_words>(1u<<26)||r.memory_bytes<12||
        !std::isfinite(r.latency_ns)||r.latency_ns<0||r.latency_ns>1e15||
        !std::isfinite(r.ns_per_word)||r.ns_per_word<=0||r.ns_per_word>1e12||
        !std::isfinite(r.transfer_ns_per_word)||r.transfer_ns_per_word<0||r.transfer_ns_per_word>1e12)fail("invalid resource descriptor");
}
bool supports(const Resource& r,Type t,Op o) noexcept {
    return valid_operation(t,o)&&(r.type_mask&AC_TYPE_BIT(t))&&(r.op_mask&AC_OP_BIT(o));
}
std::size_t capacity(const Resource& r,Op o) noexcept {
    const auto bytes=o==AC_SUM?(r.memory_bytes>=4?(r.memory_bytes-4)/4:0):r.memory_bytes/12;
    return static_cast<std::size_t>(std::min(bytes,r.max_words));
}
void Program::validate() const {
    if(nodes.empty()||nodes.size()>4096||outputs.empty()||outputs.size()>4096)fail("program size or output limit");
    std::set<std::string> names;
    for(std::size_t i=0;i<nodes.size();++i){
        auto& n=nodes[i];
        if(!ident(n.name)||!names.insert(n.name).second||!n.count||n.count>(1u<<24)||(n.type!=AC_U32&&n.type!=AC_F32))fail("invalid node "+n.name);
        if(n.op==AC_INPUT)continue;
        if(!valid_operation(n.type,n.op)||n.left>=i||(n.op!=AC_SUM&&n.right>=i))fail("invalid operation/dependency "+n.name);
        auto& a=nodes[n.left];
        if(a.type!=n.type)fail("type mismatch "+n.name);
        if(n.op==AC_SUM){if(n.count!=1)fail("sum shape");}
        else {auto& b=nodes[n.right];if(b.type!=a.type||b.count!=a.count||n.count!=a.count)fail("shape/type mismatch "+n.name);}
    }
    std::set<std::size_t> seen;for(auto id:outputs)if(id>=nodes.size()||!seen.insert(id).second)fail("invalid output");
}
Program parse_program(std::string_view source){
    Program p;std::map<std::string,std::size_t> ids;
    auto find=[&](const std::string& s){auto it=ids.find(s);if(it==ids.end())fail("unknown value "+s);return it->second;};
    bool header=false;
    for(auto& row:lines(source)){
        if(!header){if(row!=std::vector<std::string>{"computeir","1"})fail("expected computeir 1");header=true;continue;}
        Node n;
        if(row[0]=="input"&&row.size()==4){
            n.name=row[1];n.type=parse_type(row[2]);auto count=number(row[3]);if(count>(1u<<24))fail("input extent");n.count=static_cast<std::size_t>(count);
        }else if(row[0]=="let"&&row.size()>=4){
            n.name=row[1];n.op=parse_op(row[2]);if(row.size()!=(n.op==AC_SUM?4u:5u))fail("operand count");
            n.left=find(row[3]);auto& a=p.nodes[n.left];n.type=a.type;n.count=n.op==AC_SUM?1:a.count;
            if(n.op!=AC_SUM)n.right=find(row[4]);
        }else if(row[0]=="output"&&row.size()==2){p.outputs.push_back(find(row[1]));continue;}
        else fail("invalid ComputeIR statement");
        if(!ids.emplace(n.name,p.nodes.size()).second||p.nodes.size()>=4096)fail("duplicate or excessive nodes");
        p.nodes.push_back(std::move(n));
    }
    p.validate();return p;
}
Resource parse_resource(std::string_view source){
    Resource r;bool header=false;std::set<std::string> seen;
    for(auto& v:lines(source)){
        if(!header){if(v!=std::vector<std::string>{"computeml","1"})fail("expected computeml 1");header=true;continue;}
        if(v.size()<2||!seen.insert(v[0]).second)fail("duplicate or empty resource field");
        auto key=v[0];auto val=v[1];
        if(key=="types"){r.type_mask=0;for(std::size_t i=1;i<v.size();++i)r.type_mask|=AC_TYPE_BIT(parse_type(v[i]));}
        else if(key=="ops"){r.op_mask=0;for(std::size_t i=1;i<v.size();++i)r.op_mask|=AC_OP_BIT(parse_op(v[i]));}
        else {
            if(v.size()!=2)fail("unexpected resource field arity");
            if(key=="id")r.id=val;else if(key=="domain")r.domain=val;else if(key=="kind")r.kind=static_cast<ac_kind>(enum_index(kinds,val));
            else if(key=="access")r.access=static_cast<ac_access>(enum_index(accesses,val));
            else if(key=="memory_bytes")r.memory_bytes=number(val);else if(key=="max_words")r.max_words=number(val);
            else if(key=="latency_ns")r.latency_ns=real(val);else if(key=="ns_per_word")r.ns_per_word=real(val);
            else if(key=="transfer_ns_per_word")r.transfer_ns_per_word=real(val);else fail("unknown resource field "+key);
        }
    }
    for(auto key:{"id","domain","kind","access","types","ops","memory_bytes","max_words","latency_ns","ns_per_word","transfer_ns_per_word"})
        if(!seen.count(key))fail("missing resource field "+std::string(key));
    r.label=r.id;validate_resource(r);return r;
}
std::string describe_resource(const Resource& r){
    validate_resource(r);std::ostringstream s;s.imbue(std::locale::classic());s<<std::setprecision(17);
    s<<"computeml 1\nid "<<r.id<<"\ndomain "<<r.domain<<"\nkind "<<kinds[r.kind]<<"\naccess "<<accesses[r.access]<<"\ntypes";
    for(auto t:{AC_U32,AC_F32})if(r.type_mask&AC_TYPE_BIT(t))s<<" "<<type_name(t);
    s<<"\nops";for(int i=1;i<=9;++i)if(r.op_mask&AC_OP_BIT(i))s<<" "<<op_name(static_cast<Op>(i));
    s<<"\nmemory_bytes "<<r.memory_bytes<<"\nmax_words "<<r.max_words<<"\nlatency_ns "<<r.latency_ns<<"\nns_per_word "<<r.ns_per_word<<"\ntransfer_ns_per_word "<<r.transfer_ns_per_word<<"\n";
    return s.str();
}
void validate_device_description(const DeviceDescription& d){
    auto one_of=[](const std::string& value,std::initializer_list<std::string_view> choices){
        return std::find(choices.begin(),choices.end(),value)!=choices.end();
    };
    auto aligned=[](std::uint64_t n){return n && !(n&(n-1));};
    if(!ident(d.id)||!ident(d.firmware)||
       !one_of(d.bus,{"pci","usb","platform","virtual","other"})||
       !one_of(d.coherence,{"coherent","noncoherent","unknown"})||
       !one_of(d.power,{"always-on","managed","unknown"})||
       !one_of(d.reset,{"none","device","function","unknown"})||
       !((d.dma_alignment==0&&d.dma_max_bytes==0)||
         (aligned(d.dma_alignment)&&d.dma_max_bytes&&d.dma_max_bytes%d.dma_alignment==0))||
       d.registers.size()>256||d.packets.size()>256||d.queues.size()>256)
        fail("invalid device description");
    std::set<std::string> blocks,packets,queues;
    for(const auto& b:d.registers){
        if(!ident(b.name)||!blocks.insert(b.name).second||!aligned(b.alignment)||
           !b.size||b.offset%b.alignment||b.size%b.alignment||
           b.offset>std::numeric_limits<std::uint64_t>::max()-b.size)
            fail("invalid register block");
    }
    for(std::size_t i=0;i<d.registers.size();++i)
        for(std::size_t j=0;j<i;++j){
            const auto& a=d.registers[i];const auto& b=d.registers[j];
            if(a.offset<b.offset+b.size&&b.offset<a.offset+a.size)fail("overlapping register blocks");
        }
    for(const auto& p:d.packets)
        if(!ident(p.name)||!packets.insert(p.name).second||!aligned(p.alignment)||
           !p.size||p.size%p.alignment)fail("invalid command packet");
    for(const auto& q:d.queues)
        if(!ident(q.name)||!queues.insert(q.name).second||!q.depth||
           !blocks.count(q.register_block)||!packets.count(q.packet))fail("invalid device queue");
}
DeviceDescription parse_device_description(std::string_view source){
    DeviceDescription d;bool header=false;std::set<std::string> seen;
    auto boolean=[](const std::string& s){if(s=="true")return true;if(s=="false")return false;fail("invalid boolean");};
    for(const auto& v:lines(source)){
        if(!header){if(v!=std::vector<std::string>{"computeml","2"})fail("expected computeml 2");header=true;continue;}
        const auto& key=v[0];
        if(key=="register"){if(v.size()!=5)fail("register arity");d.registers.push_back({v[1],number(v[2]),number(v[3]),number(v[4])});}
        else if(key=="packet"){if(v.size()!=4)fail("packet arity");d.packets.push_back({v[1],number(v[2]),number(v[3])});}
        else if(key=="queue"){if(v.size()!=5)fail("queue arity");d.queues.push_back({v[1],v[2],v[3],number(v[4])});}
        else {
            if(v.size()!=2||!seen.insert(key).second)fail("duplicate or invalid device field");
            const auto& val=v[1];
            if(key=="id")d.id=val;else if(key=="bus")d.bus=val;else if(key=="coherence")d.coherence=val;
            else if(key=="firmware")d.firmware=val;else if(key=="power")d.power=val;else if(key=="reset")d.reset=val;
            else if(key=="dma_alignment")d.dma_alignment=number(val);else if(key=="dma_max_bytes")d.dma_max_bytes=number(val);
            else if(key=="events")d.events=boolean(val);else if(key=="interrupts")d.interrupts=boolean(val);
            else fail("unknown device field "+key);
        }
    }
    for(auto key:{"id","bus","coherence","firmware","power","reset","dma_alignment","dma_max_bytes","events","interrupts"})
        if(!seen.count(key))fail("missing device field "+std::string(key));
    validate_device_description(d);return d;
}
std::string describe_device(const DeviceDescription& d){
    validate_device_description(d);std::ostringstream s;s.imbue(std::locale::classic());
    s<<"computeml 2\nid "<<d.id<<"\nbus "<<d.bus<<"\ncoherence "<<d.coherence
     <<"\nfirmware "<<d.firmware<<"\npower "<<d.power<<"\nreset "<<d.reset
     <<"\ndma_alignment "<<d.dma_alignment<<"\ndma_max_bytes "<<d.dma_max_bytes
     <<"\nevents "<<(d.events?"true":"false")<<"\ninterrupts "<<(d.interrupts?"true":"false")<<"\n";
    for(const auto& b:d.registers)s<<"register "<<b.name<<" "<<b.offset<<" "<<b.size<<" "<<b.alignment<<"\n";
    for(const auto& p:d.packets)s<<"packet "<<p.name<<" "<<p.size<<" "<<p.alignment<<"\n";
    for(const auto& q:d.queues)s<<"queue "<<q.name<<" "<<q.register_block<<" "<<q.packet<<" "<<q.depth<<"\n";
    return s.str();
}
std::string Program::dot() const {
    validate();grafitt::imperative_graph<std::string,std::string> g(grafitt::direction::directed);
    for(auto& n:nodes)g.add_vertex(n.name);
    for(auto& n:nodes)if(n.op!=AC_INPUT){g.add_edge(nodes[n.left].name,n.name,"lhs");if(n.op!=AC_SUM)g.add_edge(nodes[n.right].name,n.name,"rhs");}
    return grafitt::vizz::to_dot(g);
}
}
