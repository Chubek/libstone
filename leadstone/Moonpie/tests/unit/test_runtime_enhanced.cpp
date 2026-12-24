#include "../../include/moonpie/runtime/value.hpp"
#include "../../include/moonpie/runtime/table_impl.hpp"
#include "../../include/moonpie/runtime/function_impl.hpp"
#include "../../include/moonpie/runtime/environment.hpp"
#include <cassert>
#include <iostream>

using namespace moonpie::runtime;

void test_lua_value_basic_types() {
    std::cout << "Testing LuaValue basic types..." << std::endl;
    
    // Nil value
    auto val_nil = LuaValue::make_nil();
    assert(val_nil.is_nil());
    assert(!val_nil.truthy());
    
    // Boolean value
    auto val_true = LuaValue::make_boolean(true);
    auto val_false = LuaValue::make_boolean(false);
    
    assert(val_true.is_boolean());
    assert(val_true.as_boolean() == true);
    assert(val_true.truthy());
    
    assert(val_false.is_boolean());
    assert(val_false.as_boolean() == false);
    assert(!val_false.truthy());
    
    // Number value
    auto val_num = LuaValue::make_number(42.5);
    assert(val_num.is_number());
    assert(val_num.as_number() == 42.5);
    assert(val_num.truthy());
    
    // String value
    auto val_str = LuaValue::make_string("hello");
    assert(val_str.is_string());
    assert(val_str.as_string() == "hello");
    assert(val_str.truthy());
    
    std::cout << "  ✓ Basic types work correctly" << std::endl;
}

void test_lua_table_operations() {
    std::cout << "Testing LuaTable operations..." << std::endl;
    
    auto table = std::make_shared<LuaTable>();
    
    // Set and get with number keys
    table->set(LuaValue::make_number(1), LuaValue::make_string("first"));
    table->set(LuaValue::make_number(2), LuaValue::make_string("second"));
    
    auto val1 = table->get(LuaValue::make_number(1));
    assert(val1.is_string());
    assert(val1.as_string() == "first");
    
    auto val2 = table->get(LuaValue::make_number(2));
    assert(val2.is_string());
    assert(val2.as_string() == "second");
    
    // Set and get with string keys
    table->set(LuaValue::make_string("name"), LuaValue::make_string("John"));
    table->set(LuaValue::make_string("age"), LuaValue::make_number(30));
    
    auto name = table->get(LuaValue::make_string("name"));
    assert(name.is_string());
    assert(name.as_string() == "John");
    
    auto age = table->get(LuaValue::make_string("age"));
    assert(age.is_number());
    assert(age.as_number() == 30);
    
    // Table length
    auto table2 = std::make_shared<LuaTable>();
    table2->set(LuaValue::make_number(1), LuaValue::make_string("a"));
    table2->set(LuaValue::make_number(2), LuaValue::make_string("b"));
    table2->set(LuaValue::make_number(3), LuaValue::make_string("c"));
    
    assert(table2->length() == 3);
    
    // Setting to nil removes key
    auto table3 = std::make_shared<LuaTable>();
    table3->set(LuaValue::make_string("key"), LuaValue::make_number(42));
    assert(table3->size() == 1);
    
    table3->set(LuaValue::make_string("key"), LuaValue::make_nil());
    assert(table3->size() == 0);
    
    // Get non-existent key returns nil
    auto val_nil = table->get(LuaValue::make_string("nonexistent"));
    assert(val_nil.is_nil());
    
    std::cout << "  ✓ Table operations work correctly" << std::endl;
}

void test_environment_scoping() {
    std::cout << "Testing Environment scoping..." << std::endl;
    
    auto global = std::make_shared<Environment>();
    
    // Define and get variable
    global->define("x", LuaValue::make_number(42));
    
    assert(global->contains("x"));
    auto val = global->get("x");
    assert(val.is_number());
    assert(val.as_number() == 42);
    
    // Set existing variable
    global->set("x", LuaValue::make_number(20));
    
    auto val2 = global->get("x");
    assert(val2.as_number() == 20);
    
    // Nested scopes
    global->set("x", LuaValue::make_number(10));
    
    auto local = std::make_shared<Environment>(global);
    local->define("y", LuaValue::make_number(20));
    
    // Local can see global
    assert(local->contains("x"));
    assert(local->get("x").as_number() == 10);
    
    // Local has its own variable
    assert(local->contains("y"));
    assert(local->get("y").as_number() == 20);
    
    // Global doesn't see local
    assert(!global->contains("y"));
    
    // Set variable in parent scope
    local->set("x", LuaValue::make_number(30));
    
    // Both see the updated value
    assert(global->get("x").as_number() == 30);
    assert(local->get("x").as_number() == 30);
    
    std::cout << "  ✓ Environment scoping works correctly" << std::endl;
}

void test_native_functions() {
    std::cout << "Testing native functions..." << std::endl;
    
    auto add_func = LuaFunction::make_native(
        [](const std::vector<LuaValue>& args) -> std::vector<LuaValue> {
            if (args.size() < 2) {
                return {LuaValue::make_nil()};
            }
            double sum = args[0].as_number() + args[1].as_number();
            return {LuaValue::make_number(sum)};
        }
    );
    
    assert(add_func->is_native());
    
    std::vector<LuaValue> args = {
        LuaValue::make_number(10),
        LuaValue::make_number(20)
    };
    
    auto results = add_func->native()(args);
    assert(results.size() == 1);
    assert(results[0].is_number());
    assert(results[0].as_number() == 30);
    
    std::cout << "  ✓ Native functions work correctly" << std::endl;
}

int main() {
    std::cout << "\n=== Running Runtime Enhanced Tests ===\n" << std::endl;
    
    try {
        test_lua_value_basic_types();
        test_lua_table_operations();
        test_environment_scoping();
        test_native_functions();
        
        std::cout << "\n✓ All tests passed!\n" << std::endl;
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "\n✗ Test failed with exception: " << e.what() << std::endl;
        return 1;
    }
}
