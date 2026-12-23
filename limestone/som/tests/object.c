#include "som.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { \
    if(!(expr)) { \
        fprintf(stderr,"%s:%d: %s (%s)\n",__FILE__,__LINE__,#expr,som_error(vm)); \
        exit(1); \
    } \
} while(0)

static void check_true(som_vm *vm,const char *source) {
    som_value value=som_eval(vm,source);
    if(value!=som_bool(vm,1)) fprintf(stderr,"false: %s\n",source);
    CHECK(value==som_bool(vm,1));
}

int main(void) {
    som_vm *vm=som_create(NULL);
    CHECK(vm);
    CHECK(som_load(vm,
        "Base = ( | alpha beta | "
        "  value: n = ( ^n + 1 ) "
        "  ---- | count other | "
        "  value: n = ( ^n + 2 ) "
        "  write: n = ( count := n ) "
        ")"));
    CHECK(som_load(vm,
        "Child = Base ( | gamma | "
        "  value: n = ( ^super value: n + 2 ) "
        "  doesNotUnderstand: selector arguments: args = ( ^args at: 2 ) "
        "  unknownGlobal: name = ( ^name ) "
        "  unresolved = ( ^MissingGlobal ) "
        "  ---- | child | "
        "  value: n = ( ^[ super value: n + 2 ] value ) "
        "  missingViaSuper = ( ^super absent ) "
        "  doesNotUnderstand: selector arguments: args = ( ^selector ) "
        ")"));
    CHECK(som_load(vm,"Rooted = nil ( ---- make = ( ^super new ) )"));
    CHECK(som_load(vm,"Sized = Array ( | tag | ---- create: n = ( ^super new: n ) )"));

    check_true(vm,"Child class superclass == Base class");
    check_true(vm,"Child class class == Metaclass");
    check_true(vm,"Metaclass class class == Metaclass");
    check_true(vm,"Object class superclass == Class");
    check_true(vm,"Class superclass == Object");
    check_true(vm,"Object superclass == nil");
    check_true(vm,"Rooted class superclass == Class");
    check_true(vm,"Rooted make class == Rooted");
    check_true(vm,"Child class name == #'Child class'");
    check_true(vm,"true class == True");
    check_true(vm,"false class superclass == Boolean");
    check_true(vm,"Symbol superclass == String");
    check_true(vm,"(Child value: 5) = 9");
    check_true(vm,"(Child new value: 5) = 8");
    check_true(vm,"(Child perform: #value: withArguments: #(5) inSuperclass: Base class) = 7");
    check_true(vm,"(Child new perform: #value: withArguments: #(5) inSuperclass: Base) = 6");
    check_true(vm,"(Child missing: 1) == #missing:");
    check_true(vm,"Child missingViaSuper == #absent");
    check_true(vm,"(Child new missing: 1 again: 42) = 42");
    check_true(vm,"Child new unresolved == #MissingGlobal");

    check_true(vm,"(Child fields at: 1) == #alpha");
    check_true(vm,"(Child fields at: 2) == #beta");
    check_true(vm,"(Child fields at: 3) == #gamma");
    check_true(vm,"(Child class fields at: 1) == #count");
    check_true(vm,"(Child class fields at: 2) == #other");
    check_true(vm,"(Child class fields at: 3) == #child");
    check_true(vm,"| instance | instance := Child new. instance instVarAt: 3 put: 9. (instance instVarNamed: #gamma) = 9");
    check_true(vm,"Child write: 19. ((Child instVarAt: 1) = 19) and: [ (Base instVarAt: 1) == nil ]");
    check_true(vm,"(Child methods at: 1) signature == #value:");
    check_true(vm,"(Child methods at: 1) holder == Child");
    check_true(vm,"(Child methods at: 1) asString = 'Child>>value:'");
    check_true(vm,"(Child class methods at: 1) holder == Child class");
    check_true(vm,"(Child methods at: 1) == (Child methods at: 1)");
    check_true(vm,"((Base methods at: 1) invokeOn: Child new with: #(5)) = 6");
    check_true(vm,"((Base class methods at: 1) invokeOn: Child with: #(5)) = 7");
    check_true(vm,"(Object methods at: 1) signature == #class");
    check_true(vm,"((Object methods at: 1) invokeOn: 5 with: #()) == Integer");
    check_true(vm,"Child respondsTo: #write:");
    check_true(vm,"(Child class hasMethod: #write:) not");
    check_true(vm,"(Child class hasMethod: #value:)");
    check_true(vm,"23 respondsTo: #+");
    check_true(vm,"(23 respondsTo: #definitelyMissing) not");
    check_true(vm,"system respondsTo: #printStackTrace");
    check_true(vm,"Array new class == Array");
    check_true(vm,"Array new length = 0");
    check_true(vm,"| a | a := Sized create: 2. (a class == Sized) and: [a length = 2]");
    check_true(vm,"| a | a := Sized new. a instVarAt: 1 put: 42. (a instVarNamed: #tag) = 42");

    CHECK(!som_eval(vm,"Integer new"));
    CHECK(strstr(som_error(vm),"cannot be allocated"));
    CHECK(!som_eval(vm,"Object class new"));
    CHECK(!som_eval(vm,"Object new doesNotExist"));
    CHECK(strstr(som_error(vm),"does not understand doesNotExist"));
    CHECK(!som_eval(vm,"Child new perform: #class inSuperclass: Integer"));
    CHECK(strstr(som_error(vm),"expected superclass"));
    CHECK(!som_eval(vm,"(Base methods at: 1) invokeOn: Object new with: #(1)"));
    CHECK(strstr(som_error(vm),"method holder"));
    som_destroy(vm);
    return 0;
}
