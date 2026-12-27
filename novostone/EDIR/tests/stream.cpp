#include <edir/stream.hpp>

#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace edir;
namespace {
void require(bool ok,const char* expression,int line) {
    if(!ok){std::cerr<<"EDIR stream regression failed at "<<line<<": "<<expression<<"\n";std::exit(1);}
}
#define REQUIRE(expr) require(bool(expr),#expr,__LINE__)
Form fixed(std::string id,Bytes prefix) {
    Form f;
    f.mnemonic=f.id=std::move(id);
    f.fixed=std::move(prefix);f.mask=Bytes(f.fixed.size(),255);
    return f;
}
Profile sample() {
    Profile p;
    p.name=p.architecture="stream-fixture";
    p.max_bytes=3;p.modes={"base","alternate"};p.default_mode="base";
    p.features={{"long",{},{}}};
    auto longer=fixed("long",{0x77,1});longer.priority=1;longer.requires_features={"long"};
    auto reserved=fixed("restricted",{0x44,0});
    reserved.mask={255,0xf0};
    Operand operand;
    operand.name="field";operand.width=4;operand.slices={{8,4,0}};operand.allowed={0,7};
    reserved.operands={operand};
    auto opaque=fixed("opaque",{0x78});opaque.availability=Availability::metadata_only;
    opaque.unavailable_reason="test unmodeled opcode";
    auto alternate=fixed("alternate",{5});alternate.modes={"alternate"};
    p.forms={fixed("short",{0x77}),longer,fixed("next",{3}),
             fixed("tail",{4,5,6}),reserved,opaque,alternate};
    return p;
}
Context enabled() {Context c;c.features={"long"};return c;}
void splits() {
    const Bytes wire{0x77,3,4,5,6,0x77,1};
    for(std::size_t split=0;split<=wire.size();++split) {
        StreamDecoder d(Codec(sample(),enabled()),16,1000);
        std::vector<DecodeResult> decoded;
        const auto pump=[&] {
            while(true) {
                auto p=d.peek();
                if(!p.result())break;
                REQUIRE(p.offset()==d.offset());
                decoded.push_back(p.result());
                REQUIRE(d.consume(p)==Status::ok);
                REQUIRE(d.consume(p)==Status::not_found);
            }
        };
        REQUIRE(d.feed(std::span<const std::uint8_t>(wire).first(split))==Status::ok);
        pump();
        REQUIRE(d.feed(std::span<const std::uint8_t>(wire).subspan(split))==Status::ok);
        pump();d.finish();
        REQUIRE(d.peek().end_of_stream());
        REQUIRE(!d.peek().truncated());
        REQUIRE(d.offset()==1000+wire.size());
        REQUIRE(decoded.size()==4);
        REQUIRE(decoded[0].lookahead==Bytes({3}));
        REQUIRE(decoded[0].form_id=="short");
        REQUIRE(decoded[1].form_id=="next");
        REQUIRE(decoded[2].form_id=="tail");
        REQUIRE(decoded[3].form_id=="long");
        StreamEncoder e(Codec(sample(),enabled()),16,1000);
        REQUIRE(e.append_exact(decoded[0]).result.status==Status::bad_operands);
        REQUIRE(e.offset()==1000 && !e.buffered());
        REQUIRE(e.append_exact_sequence(decoded));
        REQUIRE(e.take()==wire);
        REQUIRE(e.offset()==1000+wire.size());
    }
}
void transactions() {
    StreamDecoder d(Codec(sample(),enabled()),3,10),other(Codec(sample(),enabled()));
    REQUIRE(d.feed(Bytes{0x77})==Status::ok);
    const auto first=d.peek();
    REQUIRE(first.result().status==Status::need_more && first.result().required==2);
    REQUIRE(!first.truncated() && !first.end_of_stream());
    REQUIRE(d.consume(first)==Status::need_more && d.offset()==10);
    REQUIRE(d.feed(Bytes{3,4,5})==Status::limit);
    REQUIRE(d.consume(first)==Status::need_more);
    REQUIRE(d.feed(Bytes{3,4})==Status::ok);
    const auto complete=d.peek();
    REQUIRE(complete.result() && complete.result().form_id=="short");
    REQUIRE(other.consume(complete)==Status::not_found);
    REQUIRE(d.consume(first)==Status::not_found);
    REQUIRE(d.set_context({})==Status::invalid);
    REQUIRE(d.consume(complete)==Status::ok);
    REQUIRE(complete.result().original==Bytes({0x77}));
    REQUIRE(d.consume(d.peek())==Status::ok);
    REQUIRE(d.feed(Bytes{5,6})==Status::ok); // queue compaction
    REQUIRE(d.snapshot()==Bytes({4,5,6}));
    REQUIRE(d.consume(d.peek())==Status::ok);
    REQUIRE(d.offset()==15);
    Context invalid;invalid.mode="missing";
    const auto empty=d.peek();
    REQUIRE(d.set_context(invalid)==Status::bad_profile);
    REQUIRE(d.consume(empty)==Status::need_more);
    Context alt;alt.mode="alternate";
    REQUIRE(d.set_context(alt)==Status::ok);
    REQUIRE(d.consume(empty)==Status::not_found);
    REQUIRE(d.feed(Bytes{5})==Status::ok);
    REQUIRE(d.peek().result().form_id=="alternate");
    auto pre_finish=d.peek();
    d.finish();d.finish();
    REQUIRE(d.consume(pre_finish)==Status::not_found);
    REQUIRE(d.consume(d.peek())==Status::ok);
    REQUIRE(d.peek().end_of_stream());
    REQUIRE(d.feed({})==Status::invalid);
    REQUIRE(d.set_context({})==Status::invalid);
}
void recovery() {
    StreamDecoder d(Codec(sample()),8);
    REQUIRE(d.feed(Bytes{0x44,3,0x78,0xff,4,5})==Status::ok);
    REQUIRE(d.peek().result().status==Status::reserved);
    REQUIRE(d.consume(d.peek())==Status::reserved && d.offset()==0);
    REQUIRE(d.discard(9)==Status::bad_operands);
    REQUIRE(d.discard(2)==Status::ok);
    REQUIRE(d.peek().result().status==Status::unsupported);
    REQUIRE(d.consume(d.peek())==Status::unsupported && d.offset()==2);
    REQUIRE(d.discard(1)==Status::ok);
    REQUIRE(d.peek().result().status==Status::invalid);
    REQUIRE(d.consume(d.peek())==Status::invalid && d.offset()==3);
    REQUIRE(d.discard(1)==Status::ok);
    d.finish();
    REQUIRE(d.peek().truncated() && d.peek().result().status==Status::need_more);
    REQUIRE(!d.peek().end_of_stream() && d.buffered()==2);
    REQUIRE(d.discard(2)==Status::ok);
    REQUIRE(d.peek().end_of_stream());
    REQUIRE(d.offset()==6);
}
void output_bounds() {
    constexpr auto top=std::numeric_limits<std::uint64_t>::max();
    StreamDecoder d(Codec(sample()),3,top-1);
    REQUIRE(d.feed(Bytes{3,3})==Status::limit);
    REQUIRE(d.feed(Bytes{3})==Status::ok);
    REQUIRE(d.consume(d.peek())==Status::ok);
    REQUIRE(d.offset()==top);
    REQUIRE(d.feed(Bytes{3})==Status::limit);

    const Codec codec(sample());
    StreamEncoder e(codec,3,100);
    auto a=e.append_form("tail",{});
    REQUIRE(a && a.offset==100 && a.result.bytes==Bytes({4,5,6}));
    REQUIRE(e.append_mnemonic("next",{}).result.status==Status::limit);
    REQUIRE(e.offset()==103 && e.snapshot()==Bytes({4,5,6}));
    REQUIRE(e.set_context(enabled())==Status::invalid);
    REQUIRE(e.take()==Bytes({4,5,6}));
    REQUIRE(e.set_context(enabled())==Status::ok);
    REQUIRE(e.append_form("short",{}).result.status==Status::ambiguous);
    REQUIRE(e.offset()==103 && !e.buffered());
    const auto decoded=e.codec().decode(Bytes{0x77,1});
    REQUIRE(e.append_canonical(decoded));
    REQUIRE(e.append_mnemonic("next",{}));
    e.finish();e.finish();
    REQUIRE(e.append_exact(decoded).result.status==Status::invalid);
    REQUIRE(e.take()==Bytes({0x77,1,3}));
    REQUIRE(e.offset()==106 && e.set_context({})==Status::invalid);
    StreamEncoder end(codec,3,top-1);
    REQUIRE(end.append_form("tail",{}).result.status==Status::limit);
    REQUIRE(end.append_form("next",{}));
    REQUIRE(end.offset()==top);
    REQUIRE(end.append_form("next",{}).result.status==Status::limit);
    REQUIRE(end.take()==Bytes({3}));
    bool bad_capacity=false;
    try{StreamEncoder rejected(codec,2);(void)rejected;}
    catch(const std::invalid_argument&){bad_capacity=true;}
    REQUIRE(bad_capacity);
}
void mismatched_evidence() {
    Codec codec(sample(),enabled());
    StreamEncoder e(codec,8);
    auto first=codec.decode(Bytes{0x77,3});
    auto second=codec.decode(Bytes{4,5,6});
    REQUIRE(first && second);
    std::array<DecodeResult,2> sequence{first,second};
    REQUIRE(e.append_exact_sequence(sequence).result.status==Status::bad_operands);
    REQUIRE(e.offset()==0 && e.snapshot().empty());
    sequence[1]=codec.decode(Bytes{3});
    REQUIRE(e.append_exact_sequence(sequence));
    REQUIRE(e.take()==Bytes({0x77,3}));
    sequence[0].operands.push_back(8);
    REQUIRE(e.append_exact_sequence(sequence).result.status==Status::bad_operands);
    REQUIRE(e.offset()==2);
}
}
int main() {
    splits();transactions();recovery();output_bounds();mismatched_evidence();
    std::cout<<"EDIR stream regression passed\n";
}
