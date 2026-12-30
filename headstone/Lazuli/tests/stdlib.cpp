#include "lazuli/stdlib.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace lazuli;
namespace {
class TestContext final : public NativeContext {
public:
    Registry registry;
    Limits cap;
    std::set<std::string,std::less<>> loaded;
    std::set<Capability> allowed;
    std::size_t steps{};
    std::string output;
    TestContext(){install_stdlib(registry);}
    Value invoke(const Value& receiver,std::string_view method,const std::vector<Value>& args={},const Value& block={})override{
        auto fn=receiver.is_class()?registry.find_method("Class:"+receiver.dispatch_class(),method):nullptr;
        if(!fn)fn=registry.find_method(receiver.dispatch_class(),method);
        if(!fn)throw Error("missing "+receiver.dispatch_class()+"#"+std::string(method),"NoMethodError");
        return (*fn)(*this,receiver,args,block);
    }
    Value yield(const Value&,const std::vector<Value>&)override{throw Error("no test block","LocalJumpError");}
    Value constant(std::string_view name)override {auto v=registry.find_constant(name);if(!v)throw Error("missing constant","NameError");return *v;}
    void emit(std::string_view s)override{output+=s;}
    void tick()override {if(++steps>cap.max_steps)throw Error("step limit");}
    bool capability(Capability capability)const noexcept override{return allowed.contains(capability);}
    bool require(std::string_view name)override{
        if(loaded.contains(name))return false;
        if(!registry.load(name))throw Error("feature missing","LoadError");
        loaded.emplace(name);return true;
    }
    const Limits& limits()const noexcept override{return cap;}
    Value call(std::string_view name,std::string_view method,std::vector<Value> args={}){return invoke(constant(name),method,args);}
};
Value str(std::string s){return Value::string(std::move(s));}
template<class F> void raises(const char* type,F f) {
    bool got=false;try{(void)f();}catch(const Error& e){assert(e.ruby_class==type);got=true;}assert(got);
}
}
int main(){
    TestContext c;
    assert(!c.registry.find_constant("Base64"));assert(c.require("base64"));assert(!c.require("base64"));
    // Behavioral vectors based on repository RubySpec base64/* tests.
    const std::string plain="Now is the time for all good coders\nto learn Ruby";
    const std::string encoded="Tm93IGlzIHRoZSB0aW1lIGZvciBhbGwgZ29vZCBjb2RlcnMKdG8gbGVhcm4gUnVieQ==";
    assert(c.call("Base64","strict_encode64",{str(plain)}).as_string()==encoded);
    assert(c.call("Base64","strict_decode64",{str(encoded)}).as_string()==plain);
    assert(c.call("Base64","encode64",{str("hello")}).as_string()=="aGVsbG8=\n");
    assert(c.call("Base64","decode64",{str("aG Vs!bG8=\n")}).as_string()=="hello");
    assert(c.call("Base64","urlsafe_decode64",{str("_w")}).as_string()==std::string("\xff",1));
    raises("ArgumentError",[&]{return c.call("Base64","strict_decode64",{str("Zh==")});});
    c.require("digest");assert(c.require("digest/sha2"));
    const std::pair<const char*,const char*> vectors[]={
        {"Digest::MD5","900150983cd24fb0d6963f7d28e17f72"},
        {"Digest::SHA1","a9993e364706816aba3e25717850c26c9cd0d89d"},
        {"Digest::SHA256","ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
        {"Digest::SHA384","cb00753f45a35e8bb5a03d699ac65007272c32ab0eded1631a8b605a43ff5bed8086072ba1e7cc2358baeca134c825a7"},
        {"Digest::SHA512","ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f"}};
    for(auto [name,expected]:vectors){assert(c.call(name,"hexdigest",{str("abc")}).as_string()==expected);
        auto d=c.call(name,"new");c.invoke(d,"update",{str("a")});c.invoke(d,"<<",{str("bc")});
        assert(c.invoke(d,"hexdigest").as_string()==expected);assert(c.invoke(d,"hexdigest!").as_string()==expected);}
    c.require("csv");
    auto csv=c.call("CSV","parse",{str("a,\"b,b\",\r\n\"\",\"a\"\"b\",c\r\n")});
    auto& rows=csv.array_items();assert(rows.size()==2);assert(rows[0].array_items()[1].as_string()=="b,b");
    assert(rows[0].array_items()[2].is_nil());assert(rows[1].array_items()[0].as_string()=="");assert(rows[1].array_items()[1].as_string()=="a\"b");
    assert(c.call("CSV","generate_line",{rows[1]}).as_string()=="\"\",\"a\"\"b\",c\n");
    raises("CSV::MalformedCSVError",[&]{return c.call("CSV","parse",{str("\"unclosed")});});
    c.require("json");
    auto json=c.call("JSON","parse",{str("{\"a\":[1,true,null,\"\\uD83D\\uDE00\"],\"big\":9223372036854775808123}")});
    assert(hash_get(json,str("big")).as_bigint().to_string()=="9223372036854775808123");
    assert(c.call("JSON","generate",{json}).as_string()=="{\"a\":[1,true,null,\"😀\"],\"big\":9223372036854775808123}");
    raises("JSON::ParserError",[&]{return c.call("JSON","parse",{str("[1,]")});});
    raises("JSON::ParserError",[&]{return c.call("JSON","parse",{str("\"\\uD800\"")});});
    auto cyclic=Value::array();cyclic.array_items().push_back(cyclic);
    raises("JSON::NestingError",[&]{return c.call("JSON","generate",{cyclic});});cyclic.array_items().clear();
    c.require("shellwords");auto words=c.call("Shellwords","split",{str("a 'two words' \"third\\\"x\" x\\ y ''")});
    assert(words.array_items().size()==5&&words.array_items()[3].as_string()=="x y"&&words.array_items()[4].as_string().empty());
    assert(c.call("Shellwords","split",{c.call("Shellwords","join",{words})}).equal(words));
    c.require("cgi");assert(c.call("CGI","escape",{str("a b/c")}).as_string()=="a+b%2Fc");
    assert(c.call("CGI","unescapeHTML",{c.call("CGI","escapeHTML",{str("<a&\"x'>")})}).as_string()=="<a&\"x'>");
    c.require("uri");auto uri=c.call("URI","parse",{str("https://a:443/path?x=1#f")});
    assert(c.invoke(uri,"host").as_string()=="a");assert(c.invoke(uri,"port").as_int()==443);
    assert(c.invoke(uri,"request_uri").as_string()=="/path?x=1");assert(c.invoke(uri,"fragment").as_string()=="f");
    auto form=c.call("URI","decode_www_form",{str("a+b=%2F&x=3")});assert(c.call("URI","encode_www_form",{form}).as_string()=="a+b=%2F&x=3");
    raises("URI::InvalidURIError",[&]{return c.call("URI","parse",{str("https://host:bad")});});
    c.require("set");auto set=c.call("Set","new",{Value::array({Value(1),Value(2),Value(1)})});
    assert(c.invoke(set,"size").as_int()==2);c.invoke(set,"add",{Value(3)});
    assert(c.invoke(set,"include?",{Value(3)}).truthy());assert(!c.invoke(set,"include?",{Value(3.)}).truthy());
    assert(c.invoke(set,"intersection",{Value::array({Value(2),Value(4)})}).ptr()->items.size()==1);
    c.require("abbrev");auto ab=c.call("Abbrev","abbrev",{Value::array({str("ruby"),str("rules")})});
    assert(hash_get(ab,str("rub")).as_string()=="ruby"&&hash_get(ab,str("ru")).is_nil());
    c.require("prime");assert(c.call("Prime","prime?",{Value(std::int64_t(2147483647))}).truthy());
    assert(!c.call("Prime","prime?",{Value(std::int64_t(4294967295))}).truthy());
    assert(c.call("Prime","prime_division",{Value(-60)}).inspect()=="[[-1, 1], [2, 2], [3, 1], [5, 1]]");
    assert(c.call("Prime","first",{Value(5)}).inspect()=="[2, 3, 5, 7, 11]");
    c.require("stringio");auto io=c.call("StringIO","new",{str("hello\nworld")});
    assert(c.invoke(io,"gets").as_string()=="hello\n");assert(c.invoke(io,"read").as_string()=="world");
    c.invoke(io,"rewind");c.invoke(io,"write",{str("HELLO")});assert(c.invoke(io,"string").as_string()=="HELLO\nworld");
    c.invoke(io,"close");raises("IOError",[&]{return c.invoke(io,"read");});
    c.require("date");auto date=c.call("Date","new",{Value(2024),Value(2),Value(29)});
    assert(c.invoke(date,"to_s").as_string()=="2024-02-29");assert(c.invoke(date,"wday").as_int()==4);
    assert(c.invoke(c.invoke(date,"+",{Value(1)}),"iso8601").as_string()=="2024-03-01");
    raises("Date::Error",[&]{return c.call("Date","new",{Value(2023),Value(2),Value(29)});});
    raises("SecurityError",[&]{return c.call("Date","today");});
    auto t=c.call("Time","iso8601",{str("2024-02-29T23:59:59+01:00")});
    assert(c.invoke(t,"iso8601").as_string()=="2024-02-29T22:59:59Z");
    assert(c.invoke(c.invoke(t,"+",{Value(3601)}),"iso8601").as_string()=="2024-03-01T00:00:00Z");
    raises("SecurityError",[&]{return c.call("Time","now");});
    assert(c.call("Math","sqrt",{Value(81)}).as_double()==9.);assert(std::abs(c.call("Math","sin",{c.constant("Math::PI")}).as_double())<1.e-14);
    c.require("pathname");auto path=c.call("Pathname","new",{str("a/../b.txt")});
    assert(c.invoke(c.invoke(path,"cleanpath"),"to_s").as_string()=="b.txt");
    assert(c.invoke(path,"extname").as_string()==".txt");
    raises("SecurityError",[&]{return c.invoke(path,"read");});c.require("fileutils");
    raises("SecurityError",[&]{return c.call("FileUtils","pwd");});
    c.require("securerandom");raises("SecurityError",[&]{return c.call("SecureRandom","hex",{Value(4)});});
#if defined(__unix__) || defined(__APPLE__)
    c.allowed.insert(Capability::Random);auto uuid=c.call("SecureRandom","uuid").as_string();assert(uuid.size()==36&&uuid[14]=='4');
#endif
    std::cout<<"stdlib behavior vectors passed\n";
}
