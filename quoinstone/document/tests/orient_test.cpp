#include <quoinstone/orient.hpp>
#include <cassert>
#include <iostream>
using namespace quoinstone::orient;
int main(){
    assert(numerals("سال 2026 / ١٢ / ۳۴",NumeralPolicy::persian)=="سال ۲۰۲۶ / ۱۲ / ۳۴");
    assert(numerals("سال 2026 / ١٢ / ۳۴",NumeralPolicy::latin)=="سال 2026 / 12 / 34");
    assert(numerals("سال 2026 / ١٢ / ۳۴",NumeralPolicy::arabic_indic)=="سال ٢٠٢٦ / ١٢ / ٣٤");
    assert(numerals("فارسی 123",NumeralPolicy::preserve)=="فارسی 123");
    std::cout<<"numeral policy checks passed\n";
}
