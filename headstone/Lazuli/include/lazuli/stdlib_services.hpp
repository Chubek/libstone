#ifndef LAZULI_STDLIB_SERVICES_HPP
#define LAZULI_STDLIB_SERVICES_HPP
#include "stdlib.hpp"
#include <ctime>
#if defined(__unix__) || defined(__APPLE__)
#include <sys/resource.h>
#endif
namespace lazuli::stdlib_detail {
struct OptionName {
    std::string flag;bool required{};
};
inline OptionName option_name(std::string_view text) {
    auto delimiter=text.find_first_of(" =");
    auto flag=text.substr(0,delimiter);
    if(flag.size()<2||flag.front()!='-'||flag=="--"||
        (flag.starts_with("--")?flag.size()<3:flag.size()!=2))
        throw Error("invalid option descriptor","ArgumentError");
    for(auto c:flag.substr(flag.starts_with("--")?2:1))
        if(!ascii_alnum(c)&&c!='-'&&c!='_')throw Error("invalid option descriptor","ArgumentError");
    auto rest=delimiter==text.npos?std::string_view{}:text.substr(delimiter+1);
    if(rest.find_first_of("[]")!=rest.npos)throw Error("optional option values are not implemented","NotImplementedError");
    if(delimiter!=text.npos&&rest.empty())throw Error("empty option value descriptor","ArgumentError");
    return {std::string(flag),delimiter!=text.npos};
}
inline Value parser_rules(const Value& s) {
    auto rules=field(s,"rules");
    if(!rules.is_array())throw Error("uninitialized OptionParser","RuntimeError");
    return rules;
}
inline void load_optparse(Registry& r){
    klass(r,"OptionParser");
    for(auto name:{"OptionParser::ParseError","OptionParser::InvalidOption","OptionParser::MissingArgument","OptionParser::NeedlessArgument"})klass(r,name);
    register_class_method(r,"OptionParser","new",0,0,[](auto&,auto const&,auto const&,auto const&){auto p=Value::instance("OptionParser");field_set(p,"rules",Value::array());return p;});
    register_method(r,"OptionParser","on",1,any_arity,[](auto& c,auto const& s,auto const& a,auto const& b){
        expect_block(b);mutate(s);auto rules=parser_rules(s);Args names;bool needs=false;
        for(auto const& descriptor:a){
            auto text=str(descriptor);if(!text.starts_with("-"))continue;
            auto name=option_name(text);needs|=name.required;
            for(auto const& rule:rules.array_items())for(auto const& old:rule.array_items()[0].array_items())
                if(old.as_string()==name.flag)throw Error("duplicate option descriptor "+name.flag,"ArgumentError");
            for(auto const& old:names)if(old.as_string()==name.flag)throw Error("duplicate option descriptor "+name.flag,"ArgumentError");
            names.push_back(Value::string(name.flag));
        }
        if(names.empty())throw Error("option descriptor missing","ArgumentError");
        collection_limit(c,rules.array_items().size()+1);
        rules.array_items().push_back(Value::array({Value::array(std::move(names)),Value(needs),b}));return s;});
    auto parse=[](NativeContext& c,const Value& s,const Args& args){
        Args rest;
        auto rules=parser_rules(s).array_items(); // callback may mutate the live parser
        auto find=[&](std::string_view flag)->Value{
            for(auto const& rule:rules)for(auto const& name:rule.array_items()[0].array_items()){
                c.tick();if(name.as_string()==flag)return rule;}
            throw Error("invalid option: "+std::string(flag),"OptionParser::InvalidOption");
        };
        bool terminated=false;
        for(std::size_t i=0;i<args.size();++i){
            c.tick();auto token=str(args[i]);
            if(terminated||token.size()<2||token.front()!='-'){rest.push_back(args[i]);continue;}
            if(token=="--"){terminated=true;continue;}
            auto apply=[&](std::string flag,std::optional<std::string> argument){
                auto rule=find(flag);auto& fields=rule.array_items();bool takes=fields[1].truthy();
                if(takes){
                    if(!argument){if(i+1==args.size()||str(args[i+1])=="--")throw Error("missing argument: "+flag,"OptionParser::MissingArgument");argument=str(args[++i]);}
                    c.yield(fields[2],{Value::string(std::move(*argument))});
                }else{if(argument)throw Error("needless argument: "+flag,"OptionParser::NeedlessArgument");c.yield(fields[2],{Value(true)});}
            };
            if(token.starts_with("--")){
                auto eq=token.find('=');std::optional<std::string> argument;
                if(eq!=token.npos)argument=token.substr(eq+1);
                apply(token.substr(0,eq),std::move(argument));
            }else{
                for(std::size_t p=1;p<token.size();++p){
                    std::string flag="-"+token.substr(p,1);auto rule=find(flag);
                    if(rule.array_items()[1].truthy()){
                        std::optional<std::string> argument;if(p+1<token.size()){argument=token.substr(p+1);if(argument->starts_with('='))argument->erase(0,1);}
                        apply(flag,std::move(argument));break;
                    }
                    apply(flag,std::nullopt);
                }
            }
        }
        return rest;
    };
    register_method(r,"OptionParser","parse",0,any_arity,[parse](auto& c,auto const& s,auto const& a,auto const&){
        if(a.empty())throw Error("explicit argv required","ArgumentError");
        Args args=a.size()==1&&a[0].is_array()?a[0].array_items():a;return Value::array(parse(c,s,args));});
    register_method(r,"OptionParser","parse!",1,1,[parse](auto& c,auto const& s,auto const& a,auto const&){
        auto array=a[0];mutate(array);auto args=array.array_items();auto rest=parse(c,s,args);array.array_items()=std::move(rest);return array;});
}
inline std::string pretty_value(NativeContext& c,const Value& v,std::size_t width,std::size_t depth=0,std::set<const Object*>* seen_ptr=nullptr){
    c.tick();auto compact=v.inspect();if(!v.is_array()&&!v.is_hash())return compact;
    if(depth>std::min<std::size_t>(100,c.limits().max_depth)||compact.size()+depth*2<=width)return compact;
    std::set<const Object*> local;auto& seen=seen_ptr?*seen_ptr:local;
    auto ptr=v.ptr();if(!seen.insert(ptr.get()).second)return v.is_array()?"[...]":"{...}";
    bool arr=v.is_array();std::string out=arr?"[":"{";std::size_t n=0;
    auto item=[&](std::string text){if(n++)out+=',';out+='\n';out.append((depth+1)*2,' ');out+=text;check_size(out.size());};
    if(arr)for(auto const& x:v.array_items())item(pretty_value(c,x,width,depth+1,&seen));
    else for(auto const& [k,x]:v.hash_items())item(k.inspect()+"=>"+pretty_value(c,x,width,depth+1,&seen));
    if(n){out+='\n';out.append(depth*2,' ');}out+=arr?']':'}';seen.erase(ptr.get());return out;
}
inline void load_pp(Registry& r){
    klass(r,"PP");
    register_class_method(r,"PP","pp",1,3,[](auto& c,auto const&,auto const& a,auto const&){
        auto w=a.size()==3?size_arg(a[2],1024):79;
        auto text=pretty_value(c,a[0],w)+"\n";
        if(a.size()>1&&!a[1].is_nil()){c.invoke(a[1],"write",{Value::string(text)});return a[1];}
        c.emit(text);return Value{};});
    register_class_method(r,"PP","singleline_pp",1,2,[](auto& c,auto const&,auto const& a,auto const&){
        auto text=a[0].inspect();if(a.size()==2&&!a[1].is_nil()){c.invoke(a[1],"write",{Value::string(text)});return a[1];}
        c.emit(text);return Value{};});
    if(!r.find_global("pp"))r.global("pp",[](auto& c,auto const&,auto const& a,auto const&){
        for(auto const& x:a)c.emit(pretty_value(c,x,79)+"\n");
        if(a.empty())return Value{};
        if(a.size()==1)return a[0];
        return Value::array(a);});
}
struct Usage {double user{},system{},child_user{},child_system{};};
inline Usage usage(){
#if defined(__unix__) || defined(__APPLE__)
    rusage self{},children{};
    if(getrusage(RUSAGE_SELF,&self)||getrusage(RUSAGE_CHILDREN,&children))throw Error("getrusage failed","SystemCallError");
    auto seconds=[](timeval t){return double(t.tv_sec)+double(t.tv_usec)/1000000.;};
    return {seconds(self.ru_utime),seconds(self.ru_stime),seconds(children.ru_utime),seconds(children.ru_stime)};
#else
    throw Error("process resource usage unavailable on this host","NotImplementedError");
#endif
}
inline void load_benchmark(Registry& r){
    klass(r,"Benchmark",true);klass(r,"Benchmark::Tms");
    register_method(r,"Benchmark","realtime",0,0,[](auto& c,auto const&,auto const&,auto const& b){
        require_capability(c,Capability::Clock);expect_block(b);auto start=cal::steady_clock::now();c.yield(b,{});
        return Value(cal::duration<double>(cal::steady_clock::now()-start).count());});
    register_method(r,"Benchmark","measure",0,1,[](auto& c,auto const&,auto const& a,auto const& b){
        require_capability(c,Capability::Clock);expect_block(b);auto before=usage();auto start=cal::steady_clock::now();
        c.yield(b,{});auto real=cal::duration<double>(cal::steady_clock::now()-start).count();auto after=usage();
        auto v=Value::instance("Benchmark::Tms");
        double user=after.user-before.user,sys=after.system-before.system,cu=after.child_user-before.child_user,cs=after.child_system-before.child_system;
        field_set(v,"utime",Value(user));field_set(v,"stime",Value(sys));field_set(v,"cutime",Value(cu));field_set(v,"cstime",Value(cs));
        field_set(v,"total",Value(user+sys+cu+cs));field_set(v,"real",Value(real));field_set(v,"label",a.empty()?Value::string(""):Value::string(str(a[0])));return v;});
    for(auto name:{"utime","stime","cutime","cstime","total","real","label"}){
        std::string key=name;register_method(r,"Benchmark::Tms",name,0,0,[key](auto&,auto const& s,auto const&,auto const&){return field(s,key);});}
    register_method(r,"Benchmark::Tms","to_a",0,0,[](auto&,auto const& s,auto const&,auto const&){Args result;
        for(auto name:{"label","utime","stime","cutime","cstime","real"})result.push_back(field(s,name));
        return Value::array(std::move(result));});
}
inline constexpr std::array<std::string_view,6> severity_names={"DEBUG","INFO","WARN","ERROR","FATAL","ANY"};
inline std::int64_t severity(const Value& v){
    if(v.is_int()){auto n=v.as_int();if(n>=0&&n<=5)return n;}
    if(v.is_string()||v.is_symbol()){auto s=ascii_lower(v.as_string());for(std::size_t i=0;i<severity_names.size();++i)if(s==ascii_lower(std::string(severity_names[i]))||(i==5&&s=="unknown"))return static_cast<std::int64_t>(i);}
    throw Error("invalid log level","ArgumentError");
}
inline Value logger_add(NativeContext& c,const Value& s,std::int64_t level,Value message,const Value& b){
    if(level<field(s,"level").as_int())return Value(true);
    require_capability(c,Capability::Clock);
    if(message.is_nil()&&!b.is_nil())message=c.yield(b,{});
    auto text=message.is_string()?message.as_string():message.inspect();
    auto now=cal::duration_cast<cal::microseconds>(cal::system_clock::now().time_since_epoch()).count();
    auto sec=now/1000000,us=now%1000000;if(us<0){--sec;us+=1000000;}
    auto stamp=time_iso(time_value(sec,us),6);std::string level_name(severity_names[static_cast<std::size_t>(level)]);
    auto out=level_name.substr(0,1)+", ["+stamp+"] "+level_name+" -- "+field(s,"progname").to_s()+": "+text+"\n";
    c.invoke(field(s,"sink"),"write",{Value::string(std::move(out))});return Value(true);
}
inline void load_logger(Registry& r){
    klass(r,"Logger");klass(r,"Logger::Severity",true);
    for(std::size_t i=0;i<severity_names.size();++i){auto n=std::string(severity_names[i]);if(i==5)n="UNKNOWN";constant(r,"Logger::"+n,count(i));constant(r,"Logger::Severity::"+n,count(i));}
    register_class_method(r,"Logger","new",1,1,[](auto&,auto const&,auto const& a,auto const&){
        if(a[0].class_name()!="StringIO")throw Error("Logger supports a StringIO sink only","NotImplementedError");
        auto v=Value::instance("Logger");field_set(v,"sink",a[0]);field_set(v,"level",Value(0));field_set(v,"progname",Value{});return v;});
    register_method(r,"Logger","level",0,0,[](auto&,auto const& s,auto const&,auto const&){return field(s,"level");});
    register_method(r,"Logger","level=",1,1,[](auto&,auto const& s,auto const& a,auto const&){field_set(s,"level",Value(severity(a[0])));return a[0];});
    register_method(r,"Logger","progname",0,0,[](auto&,auto const& s,auto const&,auto const&){return field(s,"progname");});
    register_method(r,"Logger","progname=",1,1,[](auto&,auto const& s,auto const& a,auto const&){field_set(s,"progname",a[0]);return a[0];});
    for(std::size_t i=0;i<severity_names.size();++i){auto name=i==5?std::string("unknown"):ascii_lower(std::string(severity_names[i]));
        register_method(r,"Logger",name,0,1,[i](auto& c,auto const& s,auto const& a,auto const& b){return logger_add(c,s,static_cast<std::int64_t>(i),a.empty()?Value{}:a[0],b);});
        register_method(r,"Logger",name+"?",0,0,[i](auto&,auto const& s,auto const&,auto const&){return Value(static_cast<std::int64_t>(i)>=field(s,"level").as_int());});}
    register_method(r,"Logger","add",1,2,[](auto& c,auto const& s,auto const& a,auto const& b){return logger_add(c,s,a[0].is_nil()?5:severity(a[0]),a.size()==2?a[1]:Value{},b);});
    register_method(r,"Logger","close",0,0,[](auto& c,auto const& s,auto const&,auto const&){return c.invoke(field(s,"sink"),"close");});
}
}
namespace lazuli {
inline void install_services(Registry& r){
    using namespace stdlib_detail;
    r.feature("optparse",load_optparse);r.feature("optionparser",load_optparse);
    r.feature("pp",load_pp);r.feature("benchmark",load_benchmark);r.feature("logger",load_logger);
}
}
#endif
