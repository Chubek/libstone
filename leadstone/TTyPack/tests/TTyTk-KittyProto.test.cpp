#include <TTyTk/TTyTk-KittyProto.hpp>
#include <TTyTk/TTyTk-Automaton.hpp>
#include <TTyTk/TTyTk-InputProto.hpp>

#include <cassert>
#include <limits>
#include <type_traits>

using namespace ttytk;
using namespace ttytk::kitty;

static void same(const Key& lhs, const Key& rhs) {
    assert(lhs.codepoint == rhs.codepoint && lhs.modifiers == rhs.modifiers);
    assert(lhs.event_type == rhs.event_type && lhs.shifted == rhs.shifted);
    assert(lhs.base_layout == rhs.base_layout && lhs.text == rhs.text);
}

int main() {
    static_assert(std::is_same_v<Key, input::Key>);
    static_assert(key_code(KeyCode::F35) == 57398);
    static_assert(key_code(KeyCode::KpBegin) == 57427);
    static_assert(key_code(KeyCode::LeftControl) == 57442);
    static_assert(key_code(KeyCode::IsoLevel5Shift) == 57454);
    static_assert(all_enhancements == (Disambiguate | ReportEvents | AlternateKeys |
                                      AllKeys | AssociatedText));

    assert(decode_key("\x1b[27u").value().codepoint == U'\x1b');
    assert(decode_key("\x1b[91;5u").value().modifiers == Ctrl);
    assert(decode_key("\x1b[105;5u").value().codepoint == U'i');
    assert(encode_key(Key{U'a', Ctrl | Shift}).value() == "\x1b[97;6u");
    assert(encode_key(Key{U'w', 0, Release}).value() == "\x1b[119;1:3u");
    assert(encode_key(Key{key_code(KeyCode::Up), Ctrl, Repeat}).value() == "\x1b[1;5:2A");
    assert(decode_key("\x1b[E").value().codepoint == key_code(KeyCode::KpBegin));
    assert(decode_key("\x1b[57427~").value().codepoint == key_code(KeyCode::KpBegin));
    assert(encode_key(Key{key_code(KeyCode::F1)}, FunctionalForm::EnhancedCsi).value() == "\x1b[P");
    assert(!decode_key("\x1bOZ"));
    assert(decode_key("\x1bOR").value().codepoint == key_code(KeyCode::F3));
    assert(decode_key("\x1b[13~").value().codepoint == key_code(KeyCode::F3));
    assert(decode_key("\x1b[Z").value().modifiers == Shift);
    assert(decode_key("\x1b[97::113;5u").value().base_layout == U'q');
    const auto ime = decode_key("\x1b[0;;229:769u");
    assert(ime && ime.value().text == U"\u00e5\u0301");
    assert(decode_key("\x1b[97:65:113;6:2;65:769u").value().shifted == U'A');
    assert(decode_key("\xF0\x9F\x98\x80").value().codepoint == U'\U0001F600');
    assert(decode_key("\x9b" "97;5u").value().modifiers == Ctrl);
    assert(decode_key("\b").value().codepoint == U'\x7f');

    // Exhaust all named modifiers, event types and assigned functional identities.
    for (unsigned modifiers = 0; modifiers < 256; ++modifiers) {
        for (unsigned event = Press; event <= Release; ++event) {
            for (char32_t code = 57348; code <= 57454; ++code) {
                Key original{code, modifiers, event};
                const auto encoded = encode_key(original);
                assert(encoded);
                same(original, decode_key(encoded.value()).value());
            }
            Key original{U'a', modifiers, event, {}, U'q', U"a\u0301"};
            if (modifiers & Shift) original.shifted = U'A';
            same(original, decode_key(encode_key(original).value()).value());
        }
    }

    for (const auto invalid : {"\x1b[?31u", "\x1b[>31u", "\x1b[=31;1u", "\x1b[<u",
                               "\x1b[1;5R", "\x1b[<0;2;3M", "\x1b[97;0u",
                               "\x1b[97;1:4u", "\x1b[97;;127u", "\x1b[97;;128u",
                               "\x1b[97:65:113:99u", "\x1b[97::u", "\x1b[97;;65:u",
                               "\x1b[97;;;u", "\x1b[55296u", "\x1b[1114112u", "\x1b[4294967296u",
                               "\x1b[97;4294967296u", "\x1b[2;1;2~", "\x1b[",
                               "\x1b[97u\x1b[98u", "\x1b[97;;55296u"}) {
        assert(!decode_key(invalid));
        if (std::string_view{invalid} != "\x1b[<0;2;3M")
            assert(!input::decode_seq(invalid));
    }
    assert(!encode_key(Key{0xD800}));
    assert(!encode_key(Key{U'a', std::numeric_limits<unsigned>::max()}));
    assert(!encode_key(Key{U'a', 0, 0}));
    assert(!encode_key(Key{U'a', 0, Press, {}, {}, U"\n"}));
    assert(!encode_key(Key{U'a', 0, Press, {}, {}, std::u32string(4096, U'a')}));
    assert(!decode_key("\x1b[" + std::string(4096, '9') + "u"));

    assert(query_flags() == "\x1b[?u");
    assert(probe_request() == "\x1b[?u\x1b[c");
    assert(push_flags(31) == "\x1b[>31u");
    assert(pop_flags().value() == "\x1b[<u");
    assert(pop_flags(3).value() == "\x1b[<3u");
    assert(set_flags(3, ModeOperation::Enable).value() == "\x1b[=3;2u");
    assert(set_flags(8, ModeOperation::Disable).value() == "\x1b[=8;3u");
    assert(!pop_flags(0));
    assert(!set_flags(31, static_cast<ModeOperation>(0)));
    for (Flags mask = 0; mask <= all_enhancements; ++mask) {
        for (auto op : {ModeOperation::Replace, ModeOperation::Enable, ModeOperation::Disable}) {
            ModeCommand cmd{CommandKind::Set, mask, op};
            assert(decode_mode_command(encode_mode_command(cmd).value()).value() == cmd);
        }
        ModeCommand push{CommandKind::Push, mask};
        assert(decode_mode_command(encode_mode_command(push).value()).value() == push);
        assert(decode_flags_reply(flags_reply(mask)).value() == mask);
    }
    assert(decode_mode_command("\x1b[>u").value().flags == 0);
    assert(decode_mode_command("\x1b[<u").value().count == 1);
    assert(decode_mode_command("\x1b[=31u").value().operation == ModeOperation::Replace);
    assert(decode_mode_command(query_flags()).value().kind == CommandKind::Query);
    assert(decode_flags_reply(flags_reply(0xffffffffU)).value() == 0xffffffffU);
    for (const auto invalid : {"\x1b[?31u", "\x1b[=u", "\x1b[=2;4u", "\x1b[=2;1;3u",
                               "\x1b[>4294967296u", "\x1b[<0u", "\x1b[<2;3u", "\x1b[97;5u"})
        assert(!decode_mode_command(invalid));
    for (const auto invalid : {"\x1b[?u", "\x1b[?4294967296u", "\x1b[?1;2u", "\x1b[?+1u"})
        assert(!decode_flags_reply(invalid));

    // Exercise the real incremental CSI parser, with one-byte PTY fragments.
    Probe probe;
    Automaton parser;
    unsigned keys = 0, unhandled = 0;
    parser.on_csi = [&](const std::string_view body) {
        if (probe.observe_csi(body)) return;
        if (auto key = decode_csi_body(body); key) ++keys;
        else ++unhandled;
    };
    for (const char c : std::string{"\x1b[97;5u\x1b[?0u\x1b[?62;4c\x1b[1;5R"})
        parser.feed(std::string_view{&c, 1});
    assert(probe.support() == Support::Supported && probe.flags() == 0);
    assert(keys == 1 && unhandled == 2);
    probe.reset();
    assert(!probe.observe("\x1b[?62;c"));
    assert(probe.support() == Support::Pending);
    assert(probe.observe("\x1b[?62;4c"));
    assert(probe.support() == Support::Unsupported && !probe.flags());
    assert(!probe.observe("\x1b[?31u")); // late reply does not change completed probe
}
