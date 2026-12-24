#include "som.h"
#ifdef SOM_JIT
#include "som_jit.h"
#endif
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check(som_vm *v,int ok,const char *expression) {
    if(ok) return;
    fprintf(stderr,"%s: %s\n",expression,som_error(v));
    exit(1);
}
static void expect_int(som_vm *v,const char *expression,int64_t expected) {
    int64_t actual;
    som_value value=som_eval(v,expression);
    check(v,som_get_int(value,&actual)&&actual==expected,expression);
}
static void expect_double(som_vm *v,const char *expression,double expected) {
    double actual;
    som_value value=som_eval(v,expression);
    check(v,som_get_double(value,&actual)&&(actual==expected||(isnan(expected)&&isnan(actual))),
          expression);
}
static void expect_bool(som_vm *v,const char *expression,int expected) {
    som_value value=som_eval(v,expression);
    check(v,value==som_bool(v,expected),expression);
}
static void expect_error(som_vm *v,const char *expression,const char *message) {
    som_value value=som_eval(v,expression);
    check(v,!value&&strstr(som_error(v),message),expression);
}
static void expect_string(som_vm *v,const char *expression,const char *expected) {
    const char *actual=som_get_string(som_eval(v,expression));
    check(v,actual&&!strcmp(actual,expected),expression);
}
static void check_bigints(som_vm *v) {
    expect_error(v,"9223372036854775808","integer out of range");
#ifdef SOM_JIT
    check(v,som_jit_enable(v,1),"enable default JIT");
    check(v,som_load(v,"NumericJit = ( addOne: n = ( ^n + 1 ) )")!=NULL,"load JIT fixture");
    expect_int(v,"NumericJit new addOne: 40",41);
    size_t hits=som_jit_statistics(v).hits;
    check(v,hits>0,"checked Integer method ran natively");
#endif
    check(v,som_enable_bigints(v),"enable BigInts");
#ifdef SOM_JIT
    expect_string(v,"(NumericJit new addOne: 9223372036854775807) asString","9223372036854775808");
    expect_string(v,"(NumericJit new addOne: 9223372036854775808) asString","9223372036854775809");
    expect_int(v,"NumericJit new addOne: 20",21);
    check(v,som_jit_statistics(v).hits==hits,"enabled BigInts bypass native code");
#endif
    som_value wide=som_eval(v,"9223372036854775808");
    int64_t small=123;
    check(v,som_type(wide)==SOM_INTEGER&&!som_get_int(wide,&small)&&small==123,"wide Integer handle");
    expect_int(v,"9223372036854775808 - 1",INT64_MAX);
    expect_int(v,"-9223372036854775809 + 1",INT64_MIN);
    expect_int(v,"9223372036854775808 + -9223372036854775808",0);
    expect_string(v,"(9223372036854775807 + 1) asString","9223372036854775808");
    expect_string(v,"(-9223372036854775808 - 1) asString","-9223372036854775809");
    expect_string(v,"(-9223372036854775808 / -1) asString","9223372036854775808");
    expect_string(v,"((1 << 70) * (-1 << 70)) asString","-1393796574908163946345982392040522594123776");
    expect_int(v,"(1 << 100) >>> 100",1);
    expect_int(v,"(-1 << 100) >>> 101",-1);
    expect_int(v,"-1 >>> 64",0);
    expect_int(v,"((1 << 100) + 7) & -1 >>> 100",1);
    expect_int(v,"((1 << 100) + 7) as32BitSignedValue",7);
    expect_int(v,"(-1 << 100) bitXor: ((1 << 100) - 1)",-1);
    expect_bool(v,"(1 << 100) == 1267650600228229401496703205376",1);
    expect_bool(v,"(1 << 100) == 1267650600228229401496703205377",0);
    expect_bool(v,"((1 << 100) + 1) > (1 << 100) asDouble",1);
    expect_bool(v,"((1 << 100) - 1) < (1 << 100) asDouble",1);
    expect_bool(v,"(1 << 100) = (1 << 100) asDouble",1);
    expect_bool(v,"(1 << 100) = ((1 << 100) asDouble asInteger)",1);
    expect_double(v,"((1 << 100) + 140737488355329) asDouble",0x1.0000000000001p100);
    expect_bool(v,"(1 << 4096) < Double PositiveInfinity",1);
    expect_double(v,"(1 << 2048) // (1 << 2047)",2.0);
    expect_string(v,"(2 raisedTo: 100) asString","1267650600228229401496703205376");
    expect_string(v,"(Integer fromString: ' -1267650600228229401496703205377 ') asString",
                  "-1267650600228229401496703205377");
    expect_string(v,"'1267650600228229401496703205377' asInteger asString",
                  "1267650600228229401496703205377");
    expect_string(v,"(1393796574908163946345994737719423828691666 / 4722366482869645226041) asString",
                  "295147905179352825084");
    expect_string(v,"(-1393796574908163946345994737719423828691666 % 4722366482869645226041) asString",
                  "2643985467712931346819");
    expect_string(v,"(-1393796574908163946345994737719423828691666 rem: 4722366482869645226041) asString",
                  "-2078381015156713879222");
    expect_error(v,"(1 << 100) / 0","division by zero");
    expect_error(v,"(1 << 100) to: 5","integer out of range");
    expect_error(v,"1 << 1000000000","precision limit");
    expect_int(v,"(1 << 16383) >>> 16383",1);
    expect_error(v,"(1 << 16383) * 2","precision limit");
    expect_error(v,"(1 << 16383) + (1 << 16383)","precision limit");
    expect_int(v,"8",8);
}

int main(void) {
    som_vm *v=som_create(NULL);
    if(!v) return 1;
    expect_int(v,"-7 / 3",-2);
    expect_double(v,"-7 // 2",-3.5);
    expect_int(v,"-7 % 3",2);
    expect_int(v,"7 % -3",-2);
    expect_int(v,"-7 rem: 3",-1);
    expect_double(v,"-7.5 % 3",-1.5);
    expect_double(v,"7 % -3.0",1);
    expect_int(v,"-9223372036854775808 rem: -1",0);
    expect_int(v,"-9223372036854775808 % -1",0);
    expect_error(v,"-9223372036854775808 / -1","integer overflow");
    expect_error(v,"1.0 % 0","division by zero");

    expect_int(v,"-1 << 63",INT64_MIN);
    expect_int(v,"-3 << 5",-96);
    expect_int(v,"-1 >>> 1",INT64_MAX);
    expect_int(v,"-1 >>> 0",-1);
    expect_error(v,"1 << 63","integer overflow");
    expect_error(v,"1 << 64","shift count");
    expect_error(v,"1 >>> -1","shift count");
    expect_int(v,"-1 as32BitUnsignedValue",UINT32_MAX);
    expect_int(v,"2147483648 as32BitSignedValue",INT32_MIN);
    expect_int(v,"4294967296 as32BitUnsignedValue",0);
    expect_int(v,"0 atRandom",0);
    expect_bool(v,"1 atRandom between: -1 and: 2147483647",1);

    expect_int(v,"(Integer fromString: ' -9223372036854775808 ')",INT64_MIN);
    expect_error(v,"Integer fromString: '9223372036854775808'","integer out of range");
    expect_error(v,"Integer fromString: '2x'","invalid Integer string");
    expect_double(v,"Double fromString: '12.5e-1'",1.25);
    expect_double(v,"Double fromString: '1.2x'",NAN);
    expect_double(v,"Double PositiveInfinity",INFINITY);
    expect_double(v,"42 asDouble",42);
    expect_int(v,"-1.99 asInteger",-1);
    expect_int(v,"-1.5 round",-2);
    expect_int(v,"(Double fromString: '-9223372036854775808') asInteger",INT64_MIN);
    expect_error(v,"(Double fromString: '9223372036854775808') asInteger","integer out of range");
    expect_error(v,"Double PositiveInfinity round","integer out of range");
    expect_error(v,"(Double fromString: 'NaN') asInteger","integer out of range");
    expect_double(v,"0.0 sin",0);
    expect_double(v,"0.0 cos",1);

    expect_int(v,"25 sqrt",5);
    expect_double(v,"25.0 sqrt",5);
    expect_double(v,"999999999999999999 sqrt",1e9);
    expect_double(v,"-1 sqrt",NAN);
    expect_int(v,"-7 abs",7);
    expect_double(v,"7.25 negated",-7.25);
    expect_error(v,"-9223372036854775808 abs","integer overflow");
    expect_error(v,"-9223372036854775808 negated","integer overflow");
    expect_int(v,"-2 raisedTo: 63",INT64_MIN);
    expect_double(v,"2.5 raisedTo: 2.9",6.25);
    expect_int(v,"2 raisedTo: -1",1);
    expect_error(v,"2 raisedTo: 63","integer overflow");

    expect_bool(v,"9007199254740993 > 9007199254740992.0",1);
    expect_bool(v,"9007199254740992.0 = 9007199254740993",0);
    expect_bool(v,"9223372036854775807 < 9223372036854775808.0",1);
    expect_bool(v,"(Double fromString: 'NaN') >= 0",0);
    expect_bool(v,"1.0 between: 0 and: 2",1);
    expect_int(v,"1 min: 2.0",1);
    expect_int(v,"(2 to: 4) at: 3",4);
    expect_int(v,"(3 to: 1) length",0);
    expect_int(v,"| n | n := 0. 9 downTo: 1 by: 3 do: [:i | n := n + i]. n",18);
    expect_int(v,"| n | n := 0. 9223372036854775806 to: 9223372036854775807 by: 2 do: [:i | n := n + 1]. n",1);
    expect_double(v,"| n | n := 0.0. 0.5 to: 2.5 do: [:i | n := n + i]. n",4.5);
    check_bigints(v);
    som_destroy(v);
    som_config conf=som_defaults();
    conf.steps=100;
    v=som_create(&conf);
    if(!v) return 1;
    check(v,som_enable_bigints(v),"enable BigInts on a second VM");
    expect_error(v,"(1 << 1000) / (1 << 80)","instruction budget");
    expect_int(v,"6 * 7",42);
    som_destroy(v);
    return 0;
}
