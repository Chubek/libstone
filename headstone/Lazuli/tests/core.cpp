#include <lazuli/lazuli.hpp>
#include <cstdlib>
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

    // RubySpec core/array/{at,element_reference,element_set,slice,values_at}.
    expect("a = [1,2,3]; [a.at(-1), a.at(0.5), a.at(3), a[3,1], a[4,0]]",
           "[3, 1, nil, [], nil]");
    rejects("[1,2].at(0,1)", "ArgumentError");
    rejects("[1,2].at(0..1)", "TypeError");
    expect("class CoreArrayIndex; def to_int; 1; end; end; i = CoreArrayIndex.new; "
           "a = [1,2,3]; [a[i], a[i,i], a.values_at(i,i)]", "[2, [2], [2, 2]]");
    rejects("class CoreBadArrayIndex; def to_int; '1'; end; end; [1].at(CoreBadArrayIndex.new)",
            "TypeError");
    expect("[1,2,3,4,5].values_at(2..-2, 5..6, -1, -8, 6..4)",
           "[3, 4, nil, nil, 5, nil]");
    expect("[1,2,3,4].values_at((1..), (3...), (..2), (...2), (4..))",
           "[2, 3, 4, 4, 1, 2, 3, 1, 2]");
    expect("[1,2,3].values_at(0..-4, 0...-4)", "[]");
    rejects("[1,2,3].values_at(-4..-1)", "RangeError");
    expect("[1].values_at(9223372036854775806..9223372036854775806)", "[nil]");
    rejects("[1].values_at(0..9223372036854775807)", "RangeError");

    expect("a = [1,2,3,4,5]; other = a; x = a.slice!(-3...-1); y = a.slice!(-1); "
           "z = a.slice!(2,1); [x, y, z, a.slice!(3,0), a.slice!(1,-1), other]",
           "[[3, 4], 5, [], nil, nil, [1, 2]]");
    expect("a = [1,2,3,4]; x = a.slice!((...2)); y = a.slice!((1..)); [x,y,a]",
           "[[1, 2], [4], [3]]");
    expect("a = [nil,2]; [a.slice!(0), a]", "[nil, [2]]");
    rejects("[1].freeze.slice!(100)", "FrozenError");
    rejects("a = [1,2,3]; a[-4..-1] = []", "RangeError");
    rejects("a = [1,2,3]; a[-4,1] = []", "IndexError");
    expect("a = [1,2,3]; a[1,1] = a; a[5..6] = [4,5]; a",
           "[1, 1, 2, 3, 3, 4, 5]");
    expect("a = [1,2,3]; a[..1] = []; a[3..] = [4]; a", "[3, nil, nil, 4]");
    expect("class CoreArrayReplacement; def to_ary; [8,9]; end; end; "
           "rhs = CoreArrayReplacement.new; a = [1,2,3]; b = [1,2,3]; "
           "returned = (a[1,1] = rhs); b[1..2] = rhs; b[0] = rhs; "
           "[a, b[1..], returned.equal?(rhs), b[0].equal?(rhs)]",
           "[[1, 8, 9, 3], [8, 9], true, true]");
    expect("class CoreNilArrayReplacement; def to_ary; nil; end; end; "
           "rhs = CoreNilArrayReplacement.new; a = [1,2,3]; a[1,2] = rhs; "
           "[a.length, a[1].equal?(rhs)]", "[2, true]");
    expect("class CoreBadArrayReplacement; def to_ary; 42; end; end; a = [1,2]; "
           "begin; a[0,1] = CoreBadArrayReplacement.new; rescue TypeError; a; end", "[1, 2]");
    expect("class CoreGrowingArrayReplacement; def initialize(a); @a = a; end; "
           "def to_ary; @a << 4; [9]; end; end; a = [1,2,3]; b = [1,2,3]; "
           "a[-1,1] = CoreGrowingArrayReplacement.new(a); "
           "b[-1..-1] = CoreGrowingArrayReplacement.new(b); [a,b]",
           "[[1, 2, 3, 9], [1, 2, 9, 4]]");
    expect("class CoreFreezingArrayReplacement; def initialize(a); @a = a; end; "
           "def to_ary; @a.freeze; [9]; end; end; a = [1,2]; "
           "begin; a[0,1] = CoreFreezingArrayReplacement.new(a); rescue FrozenError; a; end", "[1, 2]");
    expect("class CoreFreezingArrayIndex; def initialize(a); @a = a; end; "
           "def to_int; @a.freeze; 0; end; end; "
           "a = [1,2]; begin; a.slice!(CoreFreezingArrayIndex.new(a)); rescue FrozenError; a; end",
           "[1, 2]");
    {
        lazuli::Options limits;
        limits.limits.max_collection = 4;
        Session limited(limits);
        auto selection = limited.eval("[1,2].values_at(0,0..3)");
        auto assignment = limited.eval("a = [1,2,3]; a[1,1] = a");
        auto receiver = limited.eval("a");
        if (selection.ok() || selection.exception_class != "RangeError" ||
            assignment.ok() || assignment.exception_class != "RangeError" ||
            !receiver.ok() || receiver.value.inspect() != "[1, 2, 3]") {
            std::cerr << "Array selections and assignments must enforce the collection limit "
                         "without changing the receiver\n";
            std::abort();
        }
        checks += 3;
    }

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
