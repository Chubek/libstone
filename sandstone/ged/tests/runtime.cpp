#include <ged/GED.hpp>
#include <cassert>
#include <array>
#include <thread>
#include <atomic>
using namespace ged;
struct ToyProvider:Provider{
    bool bad;
    explicit ToyProvider(bool b=false):bad(b){}
    EncodeResult encode(const Profile&,const Context&,const edir::Form& f,std::span<const uint64_t> values) const override {
        EncodeResult r;r.status=Status::ok;r.form_id=f.id;r.bytes={uint8_t(0xf0),uint8_t(values[0])};if(bad)r.form_id="forged";return r;
    }
    DecodeResult decode(const Profile&,const Context&,const edir::Form& f,std::span<const uint8_t> in) const override {
        DecodeResult r;
        if(in.size()<2){r.status=Status::need_more;r.required=2;return r;}
        if(in[0]!=0xf0)return r;
        r.status=Status::ok;r.form_id=f.id;r.mnemonic=f.mnemonic;r.operands={in[1]};r.original={in[0],in[1]};r.consumed=bad?3:2;return r;
    }
};

struct PrefixProvider:Provider{
    EncodeResult encode(const Profile&,const Context&,const edir::Form& f,std::span<const uint64_t> values) const override {
        EncodeResult r;r.status=Status::ok;r.form_id=f.id;r.bytes={uint8_t(values[0])};return r;
    }
    DecodeResult decode(const Profile&,const Context&,const edir::Form& f,std::span<const uint8_t> in) const override {
        DecodeResult r;
        if(in.empty()){r.status=Status::need_more;r.required=1;return r;}
        r.status=Status::ok;r.form_id=f.id;r.mnemonic=f.mnemonic;r.operands={in[0]};
        r.consumed=in.size();r.original.assign(in.begin(),in.end());return r;
    }
};

static void check_external_prefix(){
    Profile p;p.name="prefix";p.architecture="toy";p.max_bytes=2;
    edir::Form f;f.id="ext";f.mnemonic="ext";f.availability=edir::Availability::external;
    f.external_codec="prefix";f.unavailable_reason="provider";f.fixed={0xa0};f.mask={0xf0};
    edir::Operand op;op.name="x";op.width=8;f.operands.push_back(op);p.forms.push_back(f);
    f.id="long";f.fixed.push_back(0x10);f.mask.push_back(0xff);p.forms.push_back(f);
    Runtime r;r.install(p);r.register_provider("prefix",std::make_shared<PrefixProvider>());
    auto session=r.open(p.name,{},true);
    std::array<uint64_t,1> good{0xaf},bad{0xbf};
    assert(session.encode("ext",good).bytes==Bytes({0xaf}));
    assert(session.decode_external("ext",Bytes{0xaf}).operands==std::vector<uint64_t>({0xaf}));
    assert(session.encode("ext",bad).status==Status::invalid);
    assert(session.decode_external("ext",Bytes{0xbf}).status==Status::invalid);
    assert(session.encode("long",good).status==Status::invalid);
    assert(session.decode_external("long",Bytes{0xaf}).status==Status::invalid);
    assert(session.decode_external("long",Bytes{0xaf,0x10}));
    assert(session.decode_external("long",{}).status==Status::need_more);
}

static void check_compiled_sessions(){
    Limits limits;limits.decode_cache_entries=2;
    Runtime runtime(limits);
    auto rv=edir::reference_profile("rv64-mini");
    auto wasm=edir::reference_profile("wasm-mini");
    runtime.install(rv);
    auto original=runtime.open(rv.name);
    auto bytes=original.encode("rv64.add",std::array<uint64_t,3>{1,2,3}).bytes;
    assert(original.decode(bytes)&&original.cache_stats().entries==1);
    runtime.install(wasm);
    assert(runtime.open(rv.name).cache_stats().entries==1);
    runtime.install(wasm,true);
    assert(runtime.open(rv.name).cache_stats().entries==1);
    assert(runtime.remove(wasm.name));
    assert(runtime.open(rv.name).cache_stats().entries==1);

    auto external=runtime.open(rv.name,{},true);
    assert(external.decode(bytes)&&external.cache_stats().entries==1);
    runtime.register_provider("toy",std::make_shared<ToyProvider>());
    assert(runtime.open(rv.name).cache_stats().entries==1);
    auto updated=runtime.open(rv.name,{},true);
    assert(updated.cache_stats().entries==0);
    assert(updated.decode(bytes)&&updated.cache_stats().entries==1);
    assert(runtime.unregister_provider("toy"));
    assert(runtime.open(rv.name).cache_stats().entries==1);
    assert(runtime.open(rv.name,{},true).cache_stats().entries==0);
    assert(external.cache_stats().entries==1&&updated.cache_stats().entries==1);

    auto decoder=original.decoder();
    auto encoder=original.encoder();
    runtime.install(rv,true);
    auto replacement=runtime.open(rv.name);
    assert(replacement.revision()>original.revision()&&replacement.cache_stats().entries==0);
    assert(runtime.remove(rv.name));
    assert(encoder->append_form("rv64.add",std::array<uint64_t,3>{1,2,3}));
    assert(decoder->feed(encoder->take())==Status::ok);
    auto observation=decoder->peek();
    assert(observation.result().form_id=="rv64.add"&&decoder->consume(observation)==Status::ok);
}

int main(){
    check_external_prefix();
    check_compiled_sessions();
    Limits l;l.decode_cache_entries=2;l.compiled_contexts=2;Runtime r(l);
    auto p=edir::reference_profile("rv64-mini");auto name=p.name;auto revision=r.install(p);
    auto session=r.open(name);auto second=r.open(name);
    std::array<uint64_t,3> args{1,2,3};auto enc=session.encode("rv64.add",args);assert(enc&&enc.bytes.size()==4);
    auto d=session.decode(enc.bytes);assert(d&&d.operands==std::vector<uint64_t>(args.begin(),args.end()));
    assert(second.decode(enc.bytes));assert(session.cache_stats().hits==1);
    assert(session.exact(d).bytes==enc.bytes&&session.canonical(d).bytes==enc.bytes);
    std::atomic<int> count=0;std::vector<std::thread> threads;
    for(int i=0;i<8;i++)threads.emplace_back([&]{for(int j=0;j<1000;j++)if(session.decode(enc.bytes))++count;});
    for(auto& t:threads)t.join();assert(count==8000);
    auto a=session.decoder(4096);assert(a->feed(std::span(enc.bytes).first(2))==Status::ok);
    auto partial=a->peek();assert(partial.result().status==Status::need_more);
    assert(a->feed(std::span(enc.bytes).subspan(2))==Status::ok);
    assert(a->consume(partial)!=Status::ok);auto full=a->peek();assert(full.result()&&a->consume(full)==Status::ok&&a->offset()==4100);
    a->finish();assert(a->peek().end_of_stream());
    auto e=session.encoder(4096);assert(e->append_form("rv64.add",args));assert(e->take()==enc.bytes);
    std::vector<Binding> b{uint64_t(1),uint64_t(2),edir::Symbol{"loop",0}};
    auto art=session.encode_symbolic("rv64.beq",b);assert(art&&art.fixups.size()==1);
    auto rel=session.relocate(art,b,0x1000,[](std::string_view n)->std::optional<uint64_t>{return n=="loop"?std::optional<uint64_t>{0x1008}:std::nullopt;});
    assert(rel&&session.decode(rel.bytes).operands[2]==8);
    auto old=session;auto newrev=r.install(p,true);assert(newrev>revision&&old.revision()==revision);
    assert(r.remove(name)&&old.decode(enc.bytes));
    auto wasm=edir::reference_profile("wasm-mini");r.install(wasm);
    auto w=r.open(wasm.name);auto wd=w.decode(Bytes{0x41,0x83,0});assert(wd&&w.exact(wd).bytes==Bytes({0x41,0x83,0}));assert(w.canonical(wd).bytes==Bytes({0x41,3}));
    // Explicit provider policy and validation against a caller-owned external profile.
    Profile q;q.name="toy";q.architecture="toy";q.max_bytes=2;
    edir::Form f;f.id="toy.ext";f.mnemonic="ext";f.availability=edir::Availability::external;f.external_codec="toy";f.unavailable_reason="provider";
    edir::Operand op;op.name="x";op.width=8;f.operands.push_back(op);q.forms.push_back(f);
    r.install(q);r.register_provider("toy",std::make_shared<ToyProvider>());std::array<uint64_t,1> value{42};
    assert(r.open("toy").encode("toy.ext",value).status==Status::unsupported);
    auto x=r.open("toy",{},true);assert(x.encode("toy.ext",value).bytes==Bytes({0xf0,42}));
    assert(x.decode_external("toy.ext",Bytes{0xf0}).status==Status::need_more);
    assert(x.decode_external("toy.ext",Bytes{0xf0,42}).operands[0]==42);
    assert(r.unregister_provider("toy"));r.register_provider("toy",std::make_shared<ToyProvider>(true));
    auto bad=r.open("toy",{},true);assert(bad.encode("toy.ext",value).status==Status::invalid);
    assert(bad.decode_external("toy.ext",Bytes{0xf0,42}).status==Status::invalid);
    assert(x.encode("toy.ext",value));
}
