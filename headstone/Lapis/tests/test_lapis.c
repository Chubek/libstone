#define LAPIS_IMPLEMENTATION
#include "lapis.h"
#include <assert.h>

typedef struct { char bytes[256];size_t used; } sink;
static int write_sink(void *ctx,const char *p,size_t n){
    sink *s=ctx;if(n>sizeof s->bytes-s->used)return 0;
    memcpy(s->bytes+s->used,p,n);s->used+=n;return 1;
}
static lapis_value eval(lapis_vm *vm,const char *s){
    lapis_error e;lapis_value v=lapis_nil();
    lapis_status st=lapis_eval(vm,s,strlen(s),&v,&e);
    if(st)fprintf(stderr,"line %zu:%zu: %s\nsource:\n%s\n",e.line,e.column,e.message,s);
    assert(st==LAPIS_OK);return v;
}
static void integer(lapis_vm *vm,const char *s,int64_t n){lapis_value v=eval(vm,s);assert(v.type==LAPIS_INTEGER&&v.as.integer==n);}
static void boolean(lapis_vm *vm,const char *s,int b){lapis_value v=eval(vm,s);assert(v.type==LAPIS_BOOL&&v.as.boolean==b);}
static void string(lapis_vm *vm,const char *s,const char *expect){
    lapis_value v=eval(vm,s);size_t n=0;const char *p=lapis_string_data(v,&n);assert(v.type==LAPIS_STRING&&p&&n==strlen(expect)&&!memcmp(p,expect,n));
}
static void failure(lapis_vm *vm,const char *s,lapis_status expected){
    lapis_error e;lapis_value out=lapis_integer(99);
    lapis_status st=lapis_eval(vm,s,strlen(s),&out,&e);
    if(st!=expected)fprintf(stderr,"expected %d, got %d: %s\n%s\n",expected,st,e.message,s);
    assert(st==expected&&e.status==st&&e.message[0]&&out.type==LAPIS_INTEGER&&out.as.integer==99);
}
static lapis_status native_sum(lapis_vm *vm,lapis_value self,size_t argc,const lapis_value *argv,lapis_value *out,void *ctx){
    (void)vm;(void)self;assert(argc==2);if(argv[0].type!=LAPIS_INTEGER||argv[1].type!=LAPIS_INTEGER)return LAPIS_TYPE_ERROR;
    int64_t n=*(int64_t *)ctx;*out=lapis_integer(argv[0].as.integer+argv[1].as.integer+n);return LAPIS_OK;
}
int main(void){
    lapis_vm *vm=lapis_vm_new(NULL);assert(vm);
    integer(vm,"2 + 3 * 4",14);
    integer(vm,"2 ** 3 ** 2",512);
    integer(vm,"-2 ** 2",-4);
    integer(vm,"-7 / 3",-3);integer(vm,"-7 % 3",2);integer(vm,"7 % -3",-2);
    integer(vm,"x = 2\ny = x += 3\nx + y",10);
    integer(vm,"x = 1; x = x + 3; x",4);
    integer(vm,"if 0\n 10\nelsif true\n 20\nelse\n 30\nend",10);
    integer(vm,"unless false then 4 else 5 end",4);
    integer(vm,"x = 0\nwhile x < 10 do\n x += 1\n if x == 3\n next\n end\n if x == 7\n break\n end\nend\nx",7);
    integer(vm,"x = 0\nuntil x >= 4\n x += 1\nend\nx",4);
    integer(vm,"def factorial(n)\n if n < 2\n 1\n else\n n * factorial(n - 1)\n end\nend\nfactorial(8)",40320);
    integer(vm,"def twice x\n x * 2\nend\ntwice(5)",10);
    integer(vm,"def twice(x) = x*2\ntwice(7)",14);
    integer(vm,"def f(x)\n return x+1\n 0\nend\nf(9)",10);
    integer(vm,"false || 10",10);integer(vm,"0 && 5",5);
    boolean(vm,"false && missing()",0);boolean(vm,"true || missing()",1);
    boolean(vm,"not 1 == 2",1);
    string(vm,"'look' + \"up\"","lookup");
    string(vm,"\"abc\".upcase","ABC");
    string(vm,"\"a\\nb\"","a\nb");
    integer(vm,"\"123\".to_i",123);
    lapis_value floatv=eval(vm,"1.5 * 4 + 0.25");assert(floatv.type==LAPIS_FLOAT&&floatv.as.real==6.25);
    integer(vm,"a = [1,2,3]\na[-1]",3);
    integer(vm,"a = [1]\na[3] = 9\na.length",4);
    boolean(vm,"a = [1]; a[3] = 9; a[1].nil?",1);
    integer(vm,"a = [1,2]; a.push(3); a.pop",3);
    boolean(vm,"[1,2] == [1,2]",1);
    integer(vm,"h = {a: 1, :b => 2, \"c\" => 3}\nh[:a] = h[:a] + 1",2);

    integer(vm,"def factorial2(n)\n return 1 if n < 2\n n * factorial2(n-1)\nend\nfactorial2(6)",720);
    integer(vm,"x = 0\nwhile true\n x += 1\n next if x == 2\n break if x >= 5\nend\nx",5);
    integer(vm,"a = []; a << 2 << 3; a[-1]",3);
    string(vm,"s = 'a'; s << 'b'; s","ab");
    integer(vm,"def add(a,b); a+b; end; value = add 2, 3; value",5);
    integer(vm,"h = {a: 1, b: 2}; h[:b]",2);
    boolean(vm,"{a: 1} == {a: 1}",1);
    integer(vm,"[1,2,3].map { |x| x * 2 }[2]",6);
    integer(vm,"sum = 0\n5.times do |i|\n sum += i\nend\nsum",10);
    integer(vm,"[1, 2, 3].reduce(10) { |a, b| a + b }",16);
    integer(vm,"[1,2,3,4].select { |x| x.even? }.size",2);
    integer(vm,"sum = 0\n{a: 1, b: 2}.each do |k,v|\n sum += v\nend\nsum",3);
    integer(vm,"x = 10\n[1].each { |x| x += 2 }\nx",10);
    integer(vm,"def mapit(a)\n a.map { |x| x + 1 }.last\nend\nmapit([1, 2])",3);
    integer(vm,"class Counter\n def initialize(n)\n @n = n\n end\n def increment(x)\n @n += x\n end\n def value\n @n\n end\nend\nc = Counter.new(4)\nc.increment(8)\nc.value",12);
    integer(vm,"class A\n def value\n 4\n end\nend\nclass B < A\n def plus\n value + 1\n end\nend\nB.new.plus",5);
    string(vm,"class Foo\n def label\n 'hello'\n end\nend\nFoo.new.label","hello");
    sink sink1={{0},0};lapis_vm_output(vm,write_sink,&sink1);
    eval(vm,"puts 'hello'\nprint 1, 2\np [3, 4]");
    assert(sink1.used==strlen("hello\n12[3, 4]\n")&&!memcmp(sink1.bytes,"hello\n12[3, 4]\n",sink1.used));
    int64_t offset=2;assert(lapis_vm_bind(vm,"native_sum",2,2,native_sum,&offset)==LAPIS_OK);
    integer(vm,"native_sum(5, 6)",13);failure(vm,"native_sum(1)",LAPIS_ARGUMENT_ERROR);
    failure(vm,"1 / 0",LAPIS_ZERO_DIVISION);
    failure(vm,"9223372036854775807 + 1",LAPIS_RANGE_ERROR);
    failure(vm,"(-9223372036854775807 - 1) / -1",LAPIS_RANGE_ERROR);
    failure(vm,"unknown(1)",LAPIS_NAME_ERROR);
    failure(vm,"1 + 'a'",LAPIS_TYPE_ERROR);
    failure(vm,"def x(\n",LAPIS_SYNTAX);
    failure(vm,"if true\n 1",LAPIS_SYNTAX);
    failure(vm,"a = [1]; a[0] += 1",LAPIS_SYNTAX);
    failure(vm,"\"#{1}\"",LAPIS_SYNTAX);
    lapis_program *prog=NULL;lapis_error e;lapis_value v;char source[]="5+6";
    assert(lapis_compile(source,strlen(source),&prog,&e)==LAPIS_OK);memset(source,'X',sizeof source-1);
    assert(lapis_run(vm,prog,&v,&e)==LAPIS_OK&&v.as.integer==11);
    assert(lapis_run(vm,prog,&v,&e)==LAPIS_OK&&v.as.integer==11);
    FILE *f=tmpfile();assert(f&&lapis_disassemble(prog,f));fclose(f);lapis_program_free(prog);
    lapis_vm_reset(vm);integer(vm,"native_sum(1,2)",5);
    lapis_vm_free(vm);
    lapis_limits lim=lapis_default_limits();lim.steps=100;lim.call_depth=8;lim.memory=4096;
    vm=lapis_vm_new(&lim);assert(vm);
    failure(vm,"while true\n 1\nend",LAPIS_LIMIT);
    failure(vm,"def f\n f()\nend\nf()",LAPIS_LIMIT);
    failure(vm,"a = []; a[1000000] = 3",LAPIS_LIMIT);
    lapis_vm_reset(vm);integer(vm,"42",42);lapis_vm_free(vm);return 0;
}
