#include <lazuli/lazuli.hpp>
#include <cassert>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

using lazuli::Error;
using lazuli::Session;
using lazuli::Value;

int main() {
    // The following expressions are also exercised during development against
    // MRI 3.3.8 miniruby, including signed division, big integers, encodings,
    // destructive methods, collection blocks, and ordered regexp matching.
    Session vm;
    std::size_t checks = 0;
    auto expect = [&](std::string_view code,std::string_view expected) {
        auto result = vm.eval(code);
        if (!result.ok() || result.value.inspect() != expected) {
            std::cerr << code << "\n expected " << expected << "\n actual "
                      << (result.ok() ? result.value.inspect() : result.exception_class + ": " + result.message)
                      << '\n';
            std::abort();
        }
        ++checks;
    };
    auto rejects = [&](std::string_view code,std::string_view exception) {
        auto result = vm.eval(code);
        if (result.ok() || result.exception_class != exception) {
            std::cerr << "expected " << exception << " from " << code << ", got "
                      << (result.ok() ? result.value.inspect() : result.exception_class + ": " + result.message)
                      << '\n';
            std::abort();
        }
        ++checks;
    };

    for (auto [input,output] : std::initializer_list<std::pair<std::string_view,std::string_view>> {
        {"(-7).divmod(3)","[-3, 2]"},
        {"7.divmod(-3)","[-3, -2]"},
        {"(-7).remainder(3)","-1"},
        {"10**30 + 1","1000000000000000000000000000001"},
        {"(1<<100)-1","1267650600228229401496703205375"},
        {"(-1 & (1<<100))","1267650600228229401496703205376"},
        {"(-1 ^ (1<<100))","-1267650600228229401496703205377"},
        {"(-5 >> 2)","-2"},
        {"(1<<100).bit_length","101"},
        {"(-1).bit_length","0"},
        {"(-2).bit_length","1"},
        {"(-2)**(-3)","(-1/8)"},
        {"5 + Rational(1,2)","(11/2)"},
        {"(1<<80).to_s(16)","\"100000000000000000000\""},
        {"(1<<53)+1 == 9007199254740992.0","false"},
        {"(9007199254740992.0 < (1<<53)+1)","true"},
        {"(-125).round(-1)","-130"},
        {"125.round(-1)","130"},
        {"(-122).floor(-1)","-130"},
        {"(-122).ceil(-1)","-120"},
        {"(1<<100).gcd(12)","4"},
        {"Integer('0xFF')","255"},
        {"Integer('0011')","9"},
        {"'103_782 foo'.to_i","103782"},
        {"'éあ'.length","2"},
        {"'éあ'.bytesize","5"},
        {"'éあ'[1]","\"あ\""},
        {"'éあ'[-1]","\"あ\""},
        {"'éあ'.reverse","\"あé\""},
        {"'éあ'.codepoints","[233, 12354]"},
        {"'éあ'.index('あ')","1"},
        {"'abc'[3]","nil"},
        {"'abc'[3,0]","\"\""},
        {"'abc'[1..-1]","\"bc\""},
        {"'abc'[5..6]","nil"},
        {"'x'.center(4,'ab')","\"axab\""},
        {"'  a b  '.split","[\"a\", \"b\"]"},
        {"'  a b  '.split(' ',-1)","[\"a\", \"b\", \"\"]"},
        {"'1,2,,3,4,,'.split(',')","[\"1\", \"2\", \"\", \"3\", \"4\"]"},
        {"'hello'.split('',2)","[\"h\", \"ello\"]"},
        {"'hello'.split('',-1)","[\"h\", \"e\", \"l\", \"l\", \"o\", \"\"]"},
        {"'a'.split('a')","[]"},
        {"'a'.split('a',2)","[\"\", \"\"]"},
        {"'a'.gsub('', '.')","\".a.\""},
        {"'zz99'.succ","\"aaa00\""},
        {"'9-9'.succ","\"10-0\""},
        {"'abc'.tr('a-c','x-z')","\"xyz\""},
        {"'abccba'.count('a-c','^b')","4"},
        {"'abccba'.delete('b')","\"acca\""},
        {"'aaabbb'.squeeze","\"ab\""},
        {"[1,2,3][3,0]","[]"},
        {"[1,2,3][1..-1]","[2, 3]"},
        {"[3,1,2].sort","[1, 2, 3]"},
        {"[1,2,3].map {|x| x*2}","[2, 4, 6]"},
        {"[1,2,3].reduce(0) {|x,y| x+y}","6"},
        {"[1,nil,2].compact","[1, 2]"},
        {"[1,1.0,1,2].uniq","[1, 1.0, 2]"},
        {"[1,2,2,3] & [2,3]","[2, 3]"},
        {"[1,2,2,3]-[2]","[1, 3]"},
        {"[1,2,3].zip([4,5])","[[1, 4], [2, 5], [3, nil]]"},
        {"[[1,2],[3,4]].transpose","[[1, 3], [2, 4]]"},
        {"[1,2,[3,[4]]].flatten(1)","[1, 2, 3, [4]]"},
        {"[1,2,[3,[4]]].flatten","[1, 2, 3, 4]"},
        {"[1,2,3].rotate(-1)","[3, 1, 2]"},
        {"[1,2,3].minmax","[1, 3]"},
        {"[1,2,3].any? {|x| x>2}","true"},
        {"{a:1,b:2}.keys","[:a, :b]"},
        {"{a:1,b:2}.map {|k,v| [k,v*2]}","[[:a, 2], [:b, 4]]"},
        {"{a:1,b:2}.merge({b:3,c:4}) {|k,x,y| x+y}","{:a=>1, :b=>5, :c=>4}"},
        {"{a:1,b:2}.select {|k,v| v>1}","{:b=>2}"},
        {"Hash.new(7)[:foo]","7"},
        {"Hash.new {|h,k| h[k]=k.to_s }[:foo]","\"foo\""},
        {"(1...4).to_a","[1, 2, 3]"},
        {"(1..4).include?(1.5)","true"},
        {"(1..4).cover?(1.5)","true"},
        {"(1...4).last","4"},
        {"(1..4).size","4"},
        {"(1..4).map {|x| x*2}","[2, 4, 6, 8]"},
        {"/(ab)+/.match('xxababyy').captures","[\"ab\"]"},
        {"'aba'.gsub(/(a)/, '<\\1>')","\"<a>b<a>\""},
        {"'abc'.scan(/./)","[\"a\", \"b\", \"c\"]"},
        {"'x2'.match?(/[0-9]/)","true"},
        {"/a|ab/.match('ab').to_s","\"a\""},
        {"/a+?/.match('aa').to_s","\"a\""},
        {"/(a*)(a)/.match('aaa').captures","[\"aa\", \"a\"]"},
        {"/(a|ab)b/.match('abb').captures","[\"a\"]"},
        {"/a{2,4}/.match('aaaaa').to_s","\"aaaa\""},
        {"/a{2,4}?/.match('aaaaa').to_s","\"aa\""},
        {"/(?:x)?a/.match('a').to_s","\"a\""},
        {"/a/i.match?('A')","true"},
        {"'a,b;;c'.split(/[,;]+/)","[\"a\", \"b\", \"c\"]"},
        {"'ab'.split(/(?:)/,-1)","[\"a\", \"b\", \"\"]"},
        {"String.new('abc')","\"abc\""},
        {"Array.new(3) {|i| i}","[0, 1, 2]"},
        {"sprintf('%04d %s %.2f',17,'x',1.25)","\"0017 x 1.25\""},
        {"'a'.freeze.frozen?","true"},
        {"nil.to_i","0"},
        {"true & nil","false"},
        {"Integer === 5","true"},
    }) expect(input,output);

    expect("arr = [1,2]; alias_arr = arr; arr[4] = 9; alias_arr","[1, 2, nil, nil, 9]");
    expect("str = 'abc'; alias_str = str; str[1] = 'XYZ'; alias_str","\"aXYZc\"");
    expect("h = {a:1}; alias_h = h; h[:b] = 2; alias_h","{:a=>1, :b=>2}");
    expect("m = /(a)(b)?/.match('a'); [m.to_a, m.begin(0), m.end(0), m.offset(2)]","[[\"a\", \"a\", nil], 0, 1, [nil, nil]]");
    rejects("1/0","ZeroDivisionError");
    rejects("[1].freeze << 2","FrozenError");
    rejects("'a'.freeze << 'b'","FrozenError");
    rejects("{}.fetch(:missing)","KeyError");
    rejects("Integer('1junk')","ArgumentError");
    rejects("/(?=a)/.match('a')","NotImplementedError");
    rejects("/(a)\\1/.match('aa')","NotImplementedError");
    // Match checking has a deterministic work bound rather than exponential
    // backtracking; failure on a repeated ambiguity must terminate.
    expect("/(a|aa)*b/.match?('aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa')","false");

    std::cout << checks << " Lazuli Ruby core checks passed\n";
}
