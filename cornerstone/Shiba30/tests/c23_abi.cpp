#include "shiba30.h"
#include "shiba30_semantic.h"
#include <cstddef>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#define CHECK(x) do { if(!(x)) throw std::runtime_error(std::string("c23_abi line ")+std::to_string(__LINE__)+": " #x); } while(false)

static bool compile(sh_context *c,const std::string &source) {
    return sh_compile(c,source.data(),source.size(),"abi.c",nullptr);
}
static std::vector<sh_id> nodes(sh_context *c,const char *kind,const char *name) {
    std::vector<sh_id> hits,pending{sh_root(c,SH_AST)};
    while(!pending.empty()) {
        auto id=pending.back();pending.pop_back();sh_node n{};
        CHECK(sh_get(c,SH_AST,id,&n));
        if(!std::strcmp(n.kind,kind)&&!std::strcmp(n.text,name))hits.push_back(id);
        for(size_t i=n.count;i>0;--i)pending.push_back(n.children[i-1]);
    }
    return hits;
}
static sh_id only(sh_context *c,const char *kind,const char *name) {
    auto hits=nodes(c,kind,name);CHECK(hits.size()==1);return hits[0];
}
static sh_c23_type_info type(sh_context *c,sh_c23_type_id id) {
    sh_c23_type_info t{};CHECK(sh_c23_type_at(c,id,&t));return t;
}
static sh_c23_type_info nodeType(sh_context *c,sh_id id) {
    return type(c,sh_c23_type_for_node(c,id));
}
static sh_c23_member_info member(sh_context *c,sh_c23_type_id id,size_t index) {
    sh_c23_member_info m{};CHECK(sh_c23_type_member(c,id,index,&m));return m;
}
static sh_c23_declaration_info decl(sh_context *c,sh_id id) {
    sh_c23_declaration_info d{};CHECK(sh_c23_declaration_at(c,id,&d));return d;
}
static void known(sh_c23_layout l,size_t size,size_t align) {
    CHECK(l.has_size && l.size==size && l.has_alignment && l.alignment==align);
}
static void host(sh_context *c) {
    struct Node {char a; long b; int data[3]; Node *next;};
    union Variant {char raw[13]; double d;};
    struct Aligned {char c; alignas(16) int x;};
    std::string source=
      "struct Node {char a; long b; int data[3]; struct Node *next;}; "
      "typedef struct Node Node; struct Node n; "
      "union Variant {char raw[13]; double d;}; union Variant u; "
      "struct Aligned {char c; alignas(16) int x;}; struct Aligned al; "
      "struct Flex {int count; char data[];}; struct Flex fl; "
      "extern int f(int a[3], const volatile int *p, ...); "
      "int (*pa)[7]; int *ap[7]; int (*fp)(int); "
      "alignas(16) char aligned; "
      "extern int object; int object; int object=1; "
      "static int hidden; static int g(int *p) {return *p;} "
      "char str[]=\"abc\"; "
      "enum F : unsigned short {F0=0}; enum F fx; ";
    auto assertion=[&](const std::string &expr,size_t val){
        source+="static_assert("+expr+"=="+std::to_string(val)+"); ";
    };
    assertion("sizeof(Node)",sizeof(Node));assertion("alignof(struct Node)",alignof(Node));
    assertion("sizeof(n)",sizeof(Node));assertion("sizeof(n.data)",sizeof(Node::data));
    assertion("sizeof(union Variant)",sizeof(Variant));
    assertion("sizeof(struct Aligned)",sizeof(Aligned));assertion("alignof(struct Aligned)",alignof(Aligned));
    assertion("sizeof(struct Flex)",sizeof(int));
    assertion("sizeof(pa)",sizeof(int(*)[7]));assertion("sizeof(ap)",sizeof(int*[7]));
    assertion("sizeof(fp)",sizeof(int(*)(int)));assertion("sizeof(int(*)(int))",sizeof(int(*)(int)));
    assertion("sizeof(bool)",sizeof(bool));assertion("sizeof(float)",sizeof(float));
    assertion("sizeof(double)",sizeof(double));assertion("sizeof(long double)",sizeof(long double));
    assertion("sizeof(sizeof(int))",sizeof(size_t));assertion("sizeof(str)",4);
    assertion("sizeof(\"a\" \"b\\n\")",4);assertion("sizeof(enum F)",sizeof(unsigned short));
    CHECK(compile(c,source));
    CHECK(sh_semantic_status(c)==SH_SEMANTIC_CHECKED);
    auto nid=only(c,"binding","n");auto nt=nodeType(c,nid);
    CHECK(nt.kind==SH_C23_STRUCT && nt.complete && nt.members==4 && std::string(nt.tag)=="Node");
    CHECK(nt.nominal_origin!=SH_NONE);
    known(nt.layout,sizeof(Node),alignof(Node));
    auto tid=sh_c23_type_for_node(c,nid);
    size_t offsets[]={offsetof(Node,a),offsetof(Node,b),offsetof(Node,data),offsetof(Node,next)};
    for(size_t i=0;i<4;++i) {
        auto m=member(c,tid,i);CHECK(m.has_offset&&m.offset==offsets[i]&&m.declaration!=SH_NONE);
    }
    auto data=type(c,member(c,tid,2).type);
    CHECK(data.kind==SH_C23_ARRAY && data.extent==3 && data.has_extent);
    CHECK(type(c,data.inner).integer_bits==sizeof(int)*8);
    auto recursive=type(c,member(c,tid,3).type);
    CHECK(recursive.kind==SH_C23_POINTER);
    CHECK(type(c,recursive.inner).nominal_origin==nt.nominal_origin);
    known(nodeType(c,only(c,"binding","u")).layout,sizeof(Variant),alignof(Variant));
    auto atid=sh_c23_type_for_node(c,only(c,"binding","al"));
    CHECK(member(c,atid,1).offset==offsetof(Aligned,x));
    auto flex=sh_c23_type_for_node(c,only(c,"binding","fl"));
    auto fm=member(c,flex,1);
    CHECK(fm.has_offset&&fm.offset==sizeof(int));
    CHECK(!type(c,fm.type).has_extent && !type(c,fm.type).layout.has_size);
    auto fid=only(c,"binding","f"); auto ftid=sh_c23_type_for_node(c,fid);
    auto ft=type(c,ftid);CHECK(ft.kind==SH_C23_FUNCTION&&ft.variadic&&ft.parameters==2);
    CHECK(type(c,ft.inner).kind==SH_C23_INTEGER);
    auto fst=type(c,sh_c23_type_parameter(c,ftid,0));CHECK(fst.kind==SH_C23_POINTER);
    auto snd=type(c,sh_c23_type_parameter(c,ftid,1));CHECK(snd.kind==SH_C23_POINTER);
    CHECK(type(c,snd.inner).qualifiers==(SH_C23_CONST|SH_C23_VOLATILE));
    CHECK(sh_c23_type_parameter(c,ftid,2)==SH_C23_TYPE_NONE);
    auto ptrArray=nodeType(c,only(c,"binding","pa"));
    CHECK(ptrArray.kind==SH_C23_POINTER&&type(c,ptrArray.inner).kind==SH_C23_ARRAY&&type(c,ptrArray.inner).extent==7);
    auto arrayPtr=nodeType(c,only(c,"binding","ap"));
    CHECK(arrayPtr.kind==SH_C23_ARRAY&&type(c,arrayPtr.inner).kind==SH_C23_POINTER);
    auto aligned=decl(c,only(c,"binding","aligned"));
    CHECK(aligned.has_object_alignment&&aligned.object_alignment==16);
    auto object=nodes(c,"binding","object");CHECK(object.size()==3);
    CHECK(decl(c,object[0]).definition==SH_C23_DECL_ONLY);
    CHECK(decl(c,object[1]).definition==SH_C23_DECL_TENTATIVE);
    CHECK(decl(c,object[2]).definition==SH_C23_DECL_DEFINITION);
    auto hidden=decl(c,only(c,"binding","hidden"));
    CHECK(hidden.linkage==SH_C23_LINK_INTERNAL&&hidden.definition==SH_C23_DECL_TENTATIVE&&
          hidden.storage==SH_C23_STORAGE_STATIC);
    auto gid=only(c,"function","g");
    CHECK(decl(c,gid).definition==SH_C23_DECL_DEFINITION);
    auto gt=nodeType(c,gid);
    CHECK(gt.kind==SH_C23_FUNCTION&&gt.parameters==1&&!gt.variadic);
    CHECK(type(c,gt.inner).kind==SH_C23_INTEGER);
    CHECK(type(c,sh_c23_type_parameter(c,decl(c,gid).type,0)).kind==SH_C23_POINTER);
    auto e=nodeType(c,only(c,"binding","fx"));CHECK(e.kind==SH_C23_ENUM&&e.complete&&type(c,e.inner).is_unsigned);
    CHECK(sh_c23_type_count(c)>10);
}
static void definitions(sh_context *c) {
    CHECK(compile(c,"int rec(int n); int rec(int n) {return n?rec(n-1):0;}"
                    "struct Mix {double f;long i;};"
                    "struct Mix relay(struct Mix m, long n) {m.i+=n;return m;}"
                    "int variadic(int n, ...) {return n;}"
                    "void empty(void) {}"));
    CHECK(sh_semantic_status(c)==SH_SEMANTIC_CHECKED);
    auto rec=only(c,"function","rec"), prototype=only(c,"binding","rec");
    auto ref=only(c,"identifier","rec");
    auto f=nodeType(c,rec), p=nodeType(c,prototype), r=nodeType(c,ref);
    CHECK(f.kind==SH_C23_FUNCTION&&p.kind==SH_C23_FUNCTION&&r.kind==SH_C23_FUNCTION);
    CHECK(f.parameters==1&&p.parameters==1&&r.parameters==1);
    CHECK(decl(c,rec).type==sh_c23_type_for_node(c,rec));
    CHECK(decl(c,prototype).definition==SH_C23_DECL_ONLY);
    CHECK(sh_semantic_declaration(c,ref)==rec);
    CHECK(type(c,f.inner).kind==SH_C23_INTEGER);
    CHECK(type(c,sh_c23_type_parameter(c,decl(c,rec).type,0)).integer_bits==sizeof(int)*8);
    auto relay=only(c,"function","relay");auto mt=nodeType(c,relay);
    CHECK(mt.kind==SH_C23_FUNCTION&&mt.parameters==2);
    auto ret=type(c,mt.inner);
    auto arg=type(c,sh_c23_type_parameter(c,decl(c,relay).type,0));
    CHECK(ret.kind==SH_C23_STRUCT&&arg.kind==SH_C23_STRUCT&&ret.nominal_origin==arg.nominal_origin);
    CHECK(ret.members==2&&arg.members==2);
    auto var=nodeType(c,only(c,"function","variadic"));
    CHECK(var.kind==SH_C23_FUNCTION&&var.variadic&&var.parameters==1);
    auto empty=nodeType(c,only(c,"function","empty"));
    CHECK(empty.kind==SH_C23_FUNCTION&&empty.parameters==0&&!empty.variadic);
    CHECK(type(c,empty.inner).kind==SH_C23_VOID);
}
static void cross(sh_context *c) {
    sh_semantic_target t{8,16,32,32,64,32,1};
    CHECK(sh_semantic_set_target(c,&t));CHECK(sh_c23_type_count(c)==0);
    sh_c23_representations r{};CHECK(sh_c23_get_representations(c,&r)&&r.float_size==0);
    CHECK(compile(c,"struct S{int x;char y;};struct S s;static_assert(sizeof(struct S)==8);"));
    CHECK(sh_semantic_status(c)==SH_SEMANTIC_INCOMPLETE);
    CHECK(!nodeType(c,only(c,"binding","s")).layout.has_size);
    sh_semantic_alignments a{1,2,4,4,4,4,4,4,4,4};
    CHECK(sh_semantic_set_alignments(c,&a));
    r={1,4,8,12,4,SH_C23_SIZE_T_UINT,SH_C23_RECORD_NATURAL};CHECK(sh_c23_set_representations(c,&r));
    CHECK(compile(c,"struct S {char a; long b; void *p; long double d;}; struct S s;"
                    "static_assert(sizeof(s)==24);static_assert(alignof(struct S)==4);"
                    "static_assert(sizeof(void*)==4);static_assert(sizeof(int(*)(int))==4);"
                    "static_assert(sizeof(sizeof(int))==4);static_assert(sizeof(long double)==12);"
                    "static_assert(sizeof(struct S)+1==25);"));
    CHECK(sh_semantic_status(c)==SH_SEMANTIC_CHECKED);
    known(nodeType(c,only(c,"binding","s")).layout,24,4);
    CHECK(!compile(c,"struct S{char c;int x;};static_assert(sizeof(struct S)==5);"));
    CHECK(sh_semantic_status(c)==SH_SEMANTIC_INVALID);
    CHECK(!compile(c,"enum E : unsigned char { X=256 };"));
    CHECK(!compile(c,"enum E : unsigned char { X=255, Y };"));
    CHECK(!compile(c,"struct S{struct S itself;};"));
    CHECK(!compile(c,"struct S; struct S arr[2];"));
    CHECK(compile(c,"struct Bits{unsigned int x:2;}; struct Bits b; static_assert(sizeof(b)==4);"));
    CHECK(sh_semantic_status(c)==SH_SEMANTIC_INCOMPLETE);
    CHECK(!nodeType(c,only(c,"binding","b")).layout.has_size);
    CHECK(compile(c,"enum { N=3 }; constexpr int M=2; int arr[N+M]; "
                    "static_assert(sizeof(arr)==20); static_assert((unsigned int)-1==4294967295U); "
                    "static_assert((1U<<31)==2147483648U); static_assert((unsigned short)65535+1==65536);"));
    CHECK(sh_semantic_status(c)==SH_SEMANTIC_CHECKED);
    auto arr=nodeType(c,only(c,"binding","arr"));
    CHECK(arr.has_extent&&arr.extent==5&&arr.layout.has_size&&arr.layout.size==20);
    CHECK(compile(c,"int a[]={1,[3]=4,5}; char b[]={\"abc\"}; "
                    "static_assert(sizeof(a)==20); static_assert(sizeof(b)==4);"));
    CHECK(sh_semantic_status(c)==SH_SEMANTIC_CHECKED);
    CHECK(nodeType(c,only(c,"binding","a")).extent==5);
    CHECK(!compile(c,"int bad[] = {};"));
    CHECK(!compile(c,"char bad[2] = \"abc\";"));
    CHECK(compile(c,"char huge[4294967296ULL];"));
    CHECK(!nodeType(c,only(c,"binding","huge")).layout.has_size);
    CHECK(!compile(c,"static_assert(2147483647+1);"));
    CHECK(!compile(c,"static_assert(1<<32);"));
    CHECK(!compile(c,"void f(int n){struct Bad {int a[n];};}"));
    CHECK(compile(c,"typedef unsigned _BitInt(9) B; B value;"));
    auto bit=nodeType(c,only(c,"binding","value"));CHECK(bit.integer_bits==9&&bit.is_unsigned&&!bit.layout.has_size);
    CHECK(compile(c,"_Atomic(int) atom; static_assert(sizeof(atom)==4);"));
    CHECK(sh_semantic_status(c)==SH_SEMANTIC_INCOMPLETE);
    CHECK(!nodeType(c,only(c,"binding","atom")).layout.has_size);
}
int main() {
    auto *c=sh_new();
    try {CHECK(c);CHECK(sh_set_semantic_analysis(c,1));host(c);definitions(c);cross(c);sh_free(c);return 0;}
    catch(const std::exception &e){std::cerr<<e.what()<<": "<<(c?sh_error(c):"no context")<<"\n";if(c)sh_free(c);return 1;}
}
