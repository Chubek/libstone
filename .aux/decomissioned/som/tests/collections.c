#include "som.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test) do { \
    if(!(test)) { fprintf(stderr,"failed at %d: %s (%s)\n",__LINE__,#test,som_error(v)); exit(1); } \
} while(0)

static void check_true(som_vm *v,const char *src) {
    som_value value=som_eval(v,src);
    if(value!=som_bool(v,1)) {
        fprintf(stderr,"expected true: %s (%s)\n",src,som_error(v));
        exit(1);
    }
}

int main(void) {
    som_vm *v=som_create(NULL);
    CHECK(v);

    check_true(v,"Array new length = 0");
    check_true(v,"| i a | i := 0. a := Array new: 3 withAll: [i := i + 1]. "
                 "(a first = 1) && [(a last = 3) && [a sum = 6]]");
    check_true(v,"| a | a := Array new: 3 withAll: #x. "
                 "((a at: 1 put: #y) == a) && [(a at: 3) == #x]");
    check_true(v,"| a n | a := Array with: 4 with: 7 with: 11. n := 0. "
                 "a doIndexes: [:i | n := n + i]. "
                 "a from: 2 to: 3 do: [:e | n := n + e]. n = 24");
    check_true(v,"| a b | a := #(1 2 3). b := a copyFrom: 2 to: 3. "
                 "b replaceFrom: 1 to: 2 with: a startingAt: 1. "
                 "(b sum = 3) && [(a sum = 6) && [(a copyFrom: 4) length = 0]]");
    check_true(v,"| a | a := #(1 2 1). ((a indexOf: 1) = 1) "
                 "&& [((a lastIndexOf: 1) = 3) && [(a indexOf: 3) == nil]]");
    check_true(v,"((#(1 2) prependedWith: 0) extendedWith: 3) sum = 6");
    check_true(v,"(#(2 3 4) inject: 1 into: [:acc :each | acc * each]) = 24");
    check_true(v,"(#('a' 'b') join: ', ') = 'a, b'");
    CHECK(som_load(v,"SpecialArray = Array ()"));
    check_true(v,"| a | a := SpecialArray new: 2 withAll: 4. "
                 "(a class == SpecialArray) && [a sum = 8]");
    check_true(v,"(SpecialArray with: 9) class == SpecialArray");
    CHECK(!som_eval(v,"#(1) copyFrom: 1 to: 2"));
    CHECK(!som_eval(v,"Array new: -1 withAll: [42]"));
    som_value target=som_array(v,2);
    CHECK(target&&som_put(target,1,som_int(v,5)));
    som_value replace_args[]={som_int(v,1),som_int(v,2),som_array(v,1),som_int(v,1)};
    CHECK(!som_send(v,target,"replaceFrom:to:with:startingAt:",4,replace_args));
    int64_t retained=0;
    CHECK(som_get_int(som_at(target,1),&retained)&&retained==5);

    check_true(v,"| s | s := 'abc'. (s asString == s) && [(s = #abc) && [(s == #abc) not]]");
    check_true(v,"('abc' hashcode = #abc hashcode) && [('abc' hashcode = ('a' + 'bc') hashcode)]");
    check_true(v,"(#hello concatenate: 'World') == #helloWorld");
    check_true(v,"('number: ' + 42) = 'number: 42'");
    check_true(v,"('\\t\\n' isWhiteSpace && ['AbC' isLetters]) && ['019' isDigits]");
    check_true(v,"'' isWhiteSpace not && ['0a' isDigits not]");
    check_true(v,"'aOo\xc3\xb6\xc3\xa9\xc3\x89\xc3\xad\xc3\xa4' isLetters");
    check_true(v,"#'\xf0\x90\x90\x80\xe6\xbc\xa2' isLetters");
    check_true(v,"'1\xd9\xa2\xef\xbc\x93' isDigits");
    check_true(v,"'\\t\xc2\x85\xc2\xa0\xe2\x80\xa8' isWhiteSpace");
    check_true(v,"('e\xcc\x81' isLetters) not");
    check_true(v,"('\\0' isWhiteSpace) not");
    check_true(v,"('\xc0\xaf' isLetters) not");
    check_true(v,"('\xed\xa0\x80' isLetters) not");
    check_true(v,"('\xe2\x80' isLetters) not");
    check_true(v,"| parts | parts := '.a..' split: '.'. "
                 "(parts length = 4) && [(parts first = '') && [(parts last = '') && [(parts at: 2) = 'a']]]");
    check_true(v,"(('fooo' charAt: 1) = 'f') && [(('fooo' indexOf: 'oo' startingAt: 3) = 3)]");
    check_true(v,"('abc' beginsWith: #ab) && ['abc' endsWith: 'bc']");
    check_true(v,"('abc' primSubstringFrom: 4 to: 3) = ''");
    CHECK(!som_eval(v,"'abc' charAt: 0"));
    CHECK(!som_eval(v,"'abc' split: ''"));

    check_true(v,"(false && [1 / 0]) not && [true || [1 / 0]]");
    check_true(v,"(nil ifNil: [true] ifNotNil: [1 / 0]) && [1 ifNotNil: [true]]");
    check_true(v,"([:a :b :c :d | a + b + c + d] valueWithArguments: #(1 2 3 4)) = 10");
    check_true(v,"| i | i := 0. [i := i + 1. i < 3] whileTrue. i = 3");
    CHECK(!som_eval(v,"[42] whileFalse"));
    CHECK(!som_eval(v,"[:x | x] valueWithArguments: #()"));

    CHECK(som_load(v,"Returns = ("
                     "  viaArray = (#(1 2) collect: [:i | ^ i + 8]. ^ 0)"
                     "  viaCondition = ([^ 7] whileTrue: [1 / 0]. ^ 0)"
                     "  viaBody = ([true] whileTrue: [^ 6]. ^ 0)"
                     "  viaBoolean = (true && [^ 5]. ^ 0)"
                     "  escaped = (^ [^ 42])"
                     "  invoke: block = (^ block value + 1)"
                     "  escapedBlock: block = (^ 41)"
                     ")"));
    check_true(v,"(Returns new viaArray = 9) && [Returns new viaCondition = 7]");
    check_true(v,"(Returns new viaBody = 6) && [Returns new viaBoolean = 5]");
    check_true(v,"(Returns new invoke: Returns new escaped) = 42");
    som_value escaped=som_eval(v,"Returns new escaped");
    CHECK(escaped&&!som_send(v,escaped,"value",0,NULL));
    CHECK(strstr(som_error(v),"escaped"));
    check_true(v,"true");
    som_destroy(v);
    return 0;
}
