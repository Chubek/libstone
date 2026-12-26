#include "simdette/simdette.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <random>
#include <span>
#include <vector>
#if defined(__unix__) || defined(__APPLE__)
#include <sys/mman.h>
#include <unistd.h>
#endif
using namespace simdette;
#define CHECK(...) do{if(!(__VA_ARGS__)){std::cerr<<"check failed: "<<#__VA_ARGS__<<" at "<<__LINE__<<"\n";std::abort();}}while(false)
static std::mt19937_64 rnd(0x4156b715);
template<class T,class A> void integral_ops(){
    using B=batch<T,A>;using U=std::make_unsigned_t<T>;
    typename B::array_type a{},b{};
    constexpr unsigned bit_count=sizeof(T)*8;
    for(int trial=0;trial<20;++trial){
        for(std::size_t i=0;i<B::width;++i){a[i]=std::bit_cast<T>(U(rnd()));b[i]=std::bit_cast<T>(U(rnd()));}
        auto x=B::from_array(a),y=B::from_array(b);
        auto add=(x+y).array(),sub=(x-y).array(),mul=(x*y).array();auto less_than=less(x,y);auto sel=select(less_than,x,y).array();
        auto xor_= (x^y).array(),ls=(x<<3).array(),rs=logical_shift_right(x,3).array();
        for(std::size_t i=0;i<B::width;++i){
            auto u=std::uint64_t(std::bit_cast<U>(a[i])),v=std::uint64_t(std::bit_cast<U>(b[i]));
            CHECK(std::bit_cast<U>(add[i])==U(u+v));CHECK(std::bit_cast<U>(sub[i])==U(u-v));CHECK(std::bit_cast<U>(mul[i])==U(u*v));
            CHECK(std::bit_cast<U>(xor_[i])==U(u^v));CHECK(std::bit_cast<U>(ls[i])==U(u<<3));CHECK(std::bit_cast<U>(rs[i])==U(u>>3));
            CHECK(less_than[i]==(a[i]<b[i]));CHECK(sel[i]==std::min(a[i],b[i]));
        }
        CHECK((x<<bit_count).array()==B(T(0)).array());
        CHECK((x/B(T(0))).array()==B(T(0)).array());
        CHECK((x%B(T(0))).array()==B(T(0)).array());
        CHECK(byteswap(byteswap(x)).array()==a);CHECK(bit_reverse(bit_reverse(x)).array()==a);
        CHECK(rotr(rotl(x,-13),-13).array()==a);
        auto halves=interleave(x,y),original=deinterleave(halves.first,halves.second);
        CHECK(original.first.array()==a&&original.second.array()==b);
        CHECK(reverse(reverse(x)).array()==a);
        auto idx=std::array<int,B::width>{};idx.fill(-1);CHECK(permute(x,idx).array()==B(T{}).array());
    }
    if constexpr(std::is_signed_v<T>){
        auto mn=B(std::numeric_limits<T>::min()),mx=B(std::numeric_limits<T>::max());
        CHECK((mn/B(T(-1))).array()==mn.array());
        CHECK((mn%B(T(-1))).array()==B(T(0)).array());
        CHECK(sat_add(mx,B(T(1))).array()==mx.array());
        CHECK(sat_sub(mn,B(T(1))).array()==mn.array());
        CHECK(sat_mul(mn,B(T(-1))).array()==mx.array());
    } else{
        auto mx=B(std::numeric_limits<T>::max());
        CHECK(sat_add(mx,B(T(1))).array()==mx.array());
        CHECK(sat_mul(mx,B(T(2))).array()==mx.array());
        CHECK(sat_sub(B(T(0)),B(T(1))).array()==B(T(0)).array());
    }
}
template<class T,class A> void float_ops(){
    using B=batch<T,A>;typename B::array_type a{},b{};
    for(std::size_t i=0;i<B::width;++i){a[i]=T(i+1);b[i]=T(2*i+3);}
    auto x=B::from_array(a),y=B::from_array(b);
    auto z=(x*y+x).array();for(std::size_t i=0;i<B::width;++i)CHECK(z[i]==a[i]*b[i]+a[i]);
    CHECK(less(x,y).all());CHECK(not_equal(x,y).all());CHECK(!equal(x,y).any());
    auto q=B(std::numeric_limits<T>::quiet_NaN());
    CHECK(isnan(q).all());CHECK(not_equal(q,q).all());CHECK(less_equal(q,x).none());CHECK(greater_equal(q,x).none());
    CHECK(equal(B(T(0)),B(T(-0.0))).all());CHECK(signbit(-B(T(0))).all());
    CHECK(x.all()&&x.any()&&!B(T(0)).any());
    CHECK(select(less(x,y),x,y).array()==a);
    CHECK(fma(x,y,x).array()==z);
}
template<class A> void arch(){integral_ops<std::uint8_t,A>();float_ops<float,A>();}
static void all_archs(){
#ifndef SIMDETTE_TEST_DEFAULT_ONLY
    arch<scalar>();arch<sse>();arch<sse3>();arch<ssse3>();arch<sse41>();arch<sse42>();
    arch<avx>();arch<avx2>();arch<avx512>();arch<avx512bw>();arch<avx512dq>();arch<avx512vl>();
    arch<neon>();arch<sve>();arch<sve2>();arch<simd128>();arch<rvv>();
    arch<altivec>();arch<vsx>();arch<msa>();arch<lsx>();arch<lasx>();arch<zvector>();
    arch<portable128>();arch<portable256>();arch<portable512>();
#endif
    integral_ops<std::uint8_t,default_arch>();float_ops<float,default_arch>();
    integral_ops<std::int8_t,default_arch>();integral_ops<std::int16_t,default_arch>();
    integral_ops<std::uint16_t,default_arch>();integral_ops<std::int32_t,default_arch>();
    integral_ops<std::uint32_t,default_arch>();integral_ops<std::int64_t,default_arch>();
    integral_ops<std::uint64_t,default_arch>();float_ops<double,default_arch>();
}
static void memory_ops(){
    using A=portable128;using B=batch<std::int32_t,A>;
    std::array<std::int32_t,4> data{7,8,9,10};
    auto p=load_partial<std::int32_t,A>(std::span<const std::int32_t>(data).first(2),-1);
    CHECK(p.array()==(B::array_type{7,8,-1,-1}));
    auto m=mask<int,A>::from_bitmask(0b1010);
    CHECK(m.count()==2&&m.first_true()==1&&m.last_true()==3);
    auto r=load_masked<int,A>(std::span<const int>(data).first(3),m,-8);
    CHECK(r.array()==(B::array_type{-8,8,-8,-8}));
    auto g=gather<int,A>(data,B{-1,2,2,4},mask<int,A>(true),-1);
    CHECK(g.values.array()==(B::array_type{-1,9,9,-1})&&g.valid.bitmask()==6);
    auto sc=scatter<int,A>(data,B{-1,2,2,4},B{100,101,102,103});
    CHECK(sc.bitmask()==6&&data[2]==102);
    auto c=compress(B{11,22,33,44},m,-1);CHECK(c.count==2&&c.values.array()==(B::array_type{22,44,-1,-1}));
    std::array<int,1> dest{};auto cs=compress_store<int,A>(dest,B{11,22,33,44},m);CHECK(cs.written==1&&cs.matched==2&&dest[0]==22);
    auto ex=expand_load<int,A>(std::span<const int>(dest),m,-1);CHECK(ex.consumed==1&&ex.loaded.bitmask()==2&&ex.values.array()==(B::array_type{-1,22,-1,-1}));
    CHECK(store_partial<int,A>(dest,B{1,2,3,4})==1&&dest[0]==1);
    using U=batch<std::uint32_t,A>;
    CHECK(variable_shift_left(B{1,2,3,4},U{0,1,32,2}).array()==(B::array_type{1,4,0,16}));
    CHECK(scatter<int,A>(data,U{0,1,2,3},B{1,2,3,4}).all());
    CHECK(data==(B::array_type{1,2,3,4}));
    CHECK(B::from_native(p.native()).array()==p.array());
    auto large=mask<std::uint8_t,fixed_bytes<128>>::first(65);CHECK(large.count()==65&&large.last_true()==64);
    aligned_array<float> a(17,2);CHECK(reinterpret_cast<std::uintptr_t>(a.data())%Alignment==0);
    a.reset();CHECK(a.size()==17&&a[0]==0&&a[16]==0);
    aligned_vector<double> v(100,5);CHECK(reinterpret_cast<std::uintptr_t>(v.data())%Alignment==0);
}
static void conversions(){
    using A=portable128;
    auto b=batch<std::int16_t,A>{-300,-128,-1,0,1,127,128,300};
    auto n=narrow_saturate<std::int8_t>(b,b);
    CHECK(n[0]==-128&&n[7]==127&&n[8]==-128&&n[15]==127);
    auto low=widen_low<std::int16_t>(n),hi=widen_high<std::int16_t>(n);
    CHECK(low.array()==hi.array()&&low[1]==-128);
    auto f=batch<float,A>{-1.9f,0.0f,std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()};
    auto x=convert<std::uint8_t>(f);CHECK(x.width==4&&x[0]==0&&x[2]==255&&x[3]==0);
    CHECK(saturating_cast<std::int64_t>(1e100)==std::numeric_limits<std::int64_t>::max());
    CHECK(saturating_cast<std::uint64_t>(-1.0)==0);
    CHECK(float_to_half(65504.f)==0x7bff&&float_to_half(65520.f)==0x7c00);
    CHECK(float_to_half(std::ldexp(1.f,-25))==0);
    CHECK(float_to_half(std::ldexp(1.f,-24))==1);
    for(unsigned h=0;h<65536;++h){
        auto f=half_to_float(static_cast<std::uint16_t>(h));auto restored=float_to_half(f);
        if((h&0x7c00)==0x7c00&&(h&1023))CHECK((restored&0x7c00)==0x7c00&&(restored&1023));
        else CHECK(restored==h);
        auto g=bfloat16_to_float(static_cast<std::uint16_t>(h));auto br=float_to_bfloat16(g);
        if((h&0x7f80)==0x7f80&&(h&127))CHECK((br&0x7f80)==0x7f80&&(br&127));else CHECK(br==h);
    }
    auto enc=float_to_half(batch<float,A>{1,2,3,4});CHECK(half_to_float(enc)[3]==4);
    for(int i=-128;i<=127;++i)for(int j=-128;j<=127;++j){
        batch<std::int8_t,scalar> a(static_cast<std::int8_t>(i)),b(static_cast<std::int8_t>(j));
        CHECK(sat_add(a,b)[0]==std::clamp(i+j,-128,127));CHECK(sat_sub(a,b)[0]==std::clamp(i-j,-128,127));
        CHECK(sat_mul(a,b)[0]==std::clamp(i*j,-128,127));
    }
}
static void range_ops(){
    std::vector<std::uint32_t> x(103),y(103);for(std::size_t i=0;i<x.size();++i)x[i]=i;
    CHECK(transform<std::uint32_t>(x,y,[](auto b){return b+1;}));
    CHECK(y[102]==103);
    CHECK(count_if<std::uint32_t>(x,[](auto b){return b>50;})==52);
    CHECK(find_if<std::uint32_t>(x,[](auto b){return b==37;})==37);
    std::vector<std::uint32_t> z(11);
    auto result=filter<std::uint32_t>(x,z,[](auto b){return b>90;});
    CHECK(result.matched==12&&result.written==11&&z[0]==91&&z.back()==101);
    CHECK(prefix_sum<std::uint32_t>(x,y));CHECK(y[102]==5253);
    CHECK(sum_fast<std::uint32_t>(x)==sum<std::uint32_t>(x));
    CHECK(scalable_add<std::uint32_t,sve>(x,x,y)&&y[102]==204);
    CHECK(scalable_add<std::uint32_t,rvv>(x,x,y)&&y[101]==202);
    std::size_t count=0;for_each_scalable_chunk<std::uint32_t,rvv>(std::span<std::uint32_t>(x),[&](auto s){count+=s.size();});
    CHECK(count==103);
}
static void range_boundaries(){
    using A=portable128;
    for(std::size_t n=0;n<40;++n){
        std::vector<std::uint32_t> input(n),output(n,999);
        for(std::size_t i=0;i<n;++i)input[i]=static_cast<std::uint32_t>(i);
        auto pred=[](auto b){return (b%decltype(b)(3))==1;};
        auto expected=std::count_if(input.begin(),input.end(),[](auto v){return v%3==1;});
        CHECK(count_if<std::uint32_t,A>(input,pred)==static_cast<std::size_t>(expected));
        auto first=std::find_if(input.begin(),input.end(),[](auto v){return v%3==1;});
        CHECK(find_if<std::uint32_t,A>(input,pred)==static_cast<std::size_t>(first-input.begin()));
        auto copy=input;
        auto filtered=filter<std::uint32_t,A>(copy,copy,pred);
        CHECK(filtered.matched==static_cast<std::size_t>(expected)&&filtered.written==filtered.matched);
        std::vector<std::uint32_t> reference;
        std::copy_if(input.begin(),input.end(),std::back_inserter(reference),[](auto v){return v%3==1;});
        CHECK(std::equal(reference.begin(),reference.end(),copy.begin()));
        CHECK(prefix_sum<std::uint32_t,A>(input,output,7));
        std::uint32_t total=7;
        for(std::size_t i=0;i<n;++i){total+=input[i];CHECK(output[i]==total);}
        CHECK(mismatch<std::uint32_t,A>(input,input)==n);
        if(n){auto other=input;other[n-1]++;CHECK(mismatch<std::uint32_t,A>(input,other)==n-1);}
        std::vector<std::uint32_t> short_output(n+1,999);
        CHECK(!transform<std::uint32_t,A>(input,short_output,[](auto b){return b+1;}));
        CHECK(std::all_of(short_output.begin(),short_output.end(),[](auto v){return v==999;}));
    }
}
static void codec_boundaries(){
    using data::byte;
    constexpr std::array<std::string_view,7> plain{"","f","fo","foo","foob","fooba","foobar"};
    constexpr std::array<std::string_view,7> encoded{"","Zg==","Zm8=","Zm9v","Zm9vYg==","Zm9vYmE=","Zm9vYmFy"};
    for(std::size_t i=0;i<plain.size();++i){
        auto src=std::span<const byte>(reinterpret_cast<const byte*>(plain[i].data()),plain[i].size());
        std::array<char,16> out{};out.fill('!');
        auto e=data::base64_encode(src,out);
        CHECK(e.status==data::codec_status::ok&&e.written==encoded[i].size());
        CHECK(std::string_view(out.data(),e.written)==encoded[i]);
        std::array<byte,16> decoded{};decoded.fill(0xa5);
        auto d=data::base64_decode(encoded[i],decoded);
        CHECK(d.status==data::codec_status::ok&&d.written==plain[i].size());
        CHECK(std::equal(src.begin(),src.end(),decoded.begin()));
        if(!encoded[i].empty()){
            out.fill('!');
            CHECK(data::base64_encode(src,std::span<char>(out).first(encoded[i].size()-1)).status==data::codec_status::insufficient_output);
            CHECK(std::all_of(out.begin(),out.end(),[](char c){return c=='!';}));
        }
        if(!plain[i].empty()){
            decoded.fill(0xa5);
            CHECK(data::base64_decode(encoded[i],std::span<byte>(decoded).first(plain[i].size()-1)).status==data::codec_status::insufficient_output);
            CHECK(std::all_of(decoded.begin(),decoded.end(),[](byte c){return c==0xa5;}));
        }
    }
    for(auto invalid:{"A","AAA","A===","=AAA","AA=A","AA==AAAA","Zm9=","Zg==\n"}){
        std::array<byte,16> out{};out.fill(0xa5);
        CHECK(data::base64_decode(invalid,out).status==data::codec_status::invalid_input);
        CHECK(std::all_of(out.begin(),out.end(),[](byte c){return c==0xa5;}));
    }
}
static void bytes_ops(){
    using data::byte;std::vector<byte> v(433);for(byte& x:v)x=static_cast<byte>(rnd());
    for(std::size_t n=0;n<160;++n)for(byte needle:{byte(0),byte(127),byte(255),byte(42)}){
        auto s=std::span<const byte>(v).subspan(3,n);auto f=std::find(s.begin(),s.end(),needle)-s.begin();
        auto c=std::count(s.begin(),s.end(),needle);
        for(auto b:{runtime::backend::scalar,runtime::backend::sse2,runtime::backend::avx2,runtime::backend::avx512bw,runtime::backend::automatic,runtime::backend::compiled}){
            CHECK(runtime::find_byte(s,needle,b)==static_cast<std::size_t>(f));
            CHECK(runtime::count_byte(s,needle,b)==static_cast<std::size_t>(c));
        }
    }
    const std::string_view test="123456789";
    auto s=std::span<const byte>(reinterpret_cast<const byte*>(test.data()),test.size());
    CHECK(runtime::crc32c(s)==0xe3069283u&&runtime::crc32c(s,0,false)==0xe3069283u);
    CHECK(runtime::crc32c(s.subspan(4),runtime::crc32c(s.first(4)))==0xe3069283u);
    CHECK(data::validate_utf8(s).valid);
    std::array<byte,4> valid{0xf0,0x9f,0x92,0xa9},invalid{0xf4,0x90,0x80,0x80};
    CHECK(data::validate_utf8(valid).valid&&!data::validate_utf8(invalid).valid);
    CHECK(!data::validate_utf8(std::span<const byte>(valid).first(3)).valid);
    std::array<byte,3> surrogate{0xed,0xa0,0x80},overlong{0xe0,0x80,0x80};
    CHECK(!data::validate_utf8(surrogate).valid&&!data::validate_utf8(overlong).valid);
    std::array<char,18> hex{};std::array<byte,9> decoded{};
    CHECK(data::hex_encode(s,hex).written==18&&data::hex_decode(std::string_view(hex.data(),hex.size()),decoded).written==9);
    CHECK(std::equal(s.begin(),s.end(),decoded.begin()));
    CHECK(data::hex_decode("zz",decoded).status==data::codec_status::invalid_input);
    std::array<char,12> b64{};CHECK(data::base64_encode(s,b64).written==12);
    CHECK(std::string_view(b64.data(),b64.size())=="MTIzNDU2Nzg5");
    CHECK(data::base64_decode(std::string_view(b64.data(),b64.size()),decoded).written==9);
    CHECK(std::equal(s.begin(),s.end(),decoded.begin()));
    CHECK(data::base64_decode("Zh==",decoded).status==data::codec_status::invalid_input);
    CHECK(data::base64_decode("Zg==",decoded).written==1&&decoded[0]=='f');
    CHECK(data::base64_decode("Zm8=",decoded).written==2&&decoded[1]=='o');
    CHECK(data::base64_decode("====",decoded).status==data::codec_status::invalid_input);
    CHECK(runtime::dispatch_compiled([](auto a){return architecture_traits<decltype(a)>::name.size();})>0);
    std::array<byte,5> text{'A','z','B',255,'Q'},changed{};
    CHECK(data::lower(text,changed)&&changed==(std::array<byte,5>{'a','z','b',255,'q'}));
#if defined(__unix__) || defined(__APPLE__)
    const auto pagesize=static_cast<std::size_t>(sysconf(_SC_PAGESIZE));
    auto mem=static_cast<byte*>(mmap(nullptr,pagesize*2,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0));
    CHECK(mem!=MAP_FAILED);CHECK(mprotect(mem+pagesize,pagesize,PROT_NONE)==0);
    byte* p=mem+pagesize-1;*p=17;auto span=std::span<const byte>(p,1);
    CHECK(runtime::find_byte(span,17)==0&&runtime::count_byte(span,17)==1&&runtime::find_byte(span,0)==1);
    CHECK(load_partial<byte,portable512>(span,0)[0]==17);
    CHECK(store_partial<byte,portable512>(std::span<byte>(p,1),batch<byte,portable512>(byte(9)))==1&&*p==9);
    munmap(mem,pagesize*2);
#endif
}
static void domain(){
    using MB=batch<float,portable128>;
    auto it=mandelbrot_iterations(MB{0,3,-2,1},MB(0.0f),20);
    CHECK(it[0]==20&&it[1]==1&&it[2]==20&&it[3]==3);

    using B=complex_batch<float,portable128>;
    auto a=B::load(std::array<std::complex<float>,2>{{{1,2},{3,-4}}});
    auto b=B::load(std::array<std::complex<float>,2>{{{3,4},{1,2}}});
    auto c=a*b;CHECK(c.real[0]==-5&&c.imag[0]==10);CHECK(a.norm()[1]==25);
    std::array<float,3> src{1,2,3};std::array<float,2> taps{1,2},out{};
    CHECK(fir_valid<float>(src,taps,out)&&out[0]==5&&out[1]==8);
    using P=image::rgba_batch<portable128>;
    auto foreground=P::load(std::array<image::rgba8,1>{{{255,0,0,128}}});
    auto background=P::load(std::array<image::rgba8,1>{{{0,0,255,255}}});
    auto q=foreground.over_opaque(background);
    CHECK(q.r[0]==128&&q.b[0]==127&&q.a[0]==255);
}
int main(){all_archs();memory_ops();conversions();range_ops();range_boundaries();codec_boundaries();bytes_ops();domain();std::cout<<"portable SIMD, "<<architecture_traits<default_arch>::name<<": passed\n";}
