#include "ZethaCRYPT.hpp"

#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace {

using zetha::crypt::CryptErrc;
using zetha::crypt::EncryptedValue;
using zetha::crypt::Error;
using zetha::crypt::SecureBuffer;
using zetha::crypt::SerializedRecord;
using zetha::crypt::ZethaCRYPT;
using zetha::crypt::ZethaCryptKV;
using ByteVec = ZethaCRYPT::ByteVec;

template <class T>
bool is_err(const std::variant<T, Error>& v) {
    return std::holds_alternative<Error>(v);
}

bool is_err(const std::optional<Error>& v) {
    return v.has_value();
}

ByteVec to_bytes(std::string_view s) {
    ByteVec out(s.size());
    if (!s.empty()) {
        std::memcpy(out.data(), s.data(), s.size());
    }
    return out;
}

std::string to_string(const ByteVec& v) {
    return {reinterpret_cast<const char*>(v.data()), v.size()};
}

void test_key_and_nonce_generation() {
    SecureBuffer k1 = ZethaCRYPT::generate_key();
    SecureBuffer k2 = ZethaCRYPT::generate_key();
    assert(k1.size() == zetha::crypt::CRYPT_KEY_BYTES);
    assert(k2.size() == zetha::crypt::CRYPT_KEY_BYTES);
    // Two generated keys must (overwhelmingly) differ.
    assert(std::memcmp(k1.data(), k2.data(), k1.size()) != 0);

    const auto n1 = ZethaCRYPT::generate_nonce();
    const auto n2 = ZethaCRYPT::generate_nonce();
    assert(n1 != n2);
}

void test_encrypt_decrypt_round_trip() {
    SecureBuffer key = ZethaCRYPT::generate_key();
    const ByteVec plain = to_bytes("hello zetha crypt");

    auto enc = ZethaCRYPT::encrypt(plain, {key.data(), key.size()});
    assert(!is_err(enc));
    const auto& ev = std::get<EncryptedValue>(enc);
    assert(ev.plain_size == plain.size());
    assert(ev.cipher.size() ==
           plain.size() + zetha::crypt::CRYPT_ZEROBYTES - zetha::crypt::CRYPT_BOXZEROBYTES);

    auto dec = ZethaCRYPT::decrypt(ev, {key.data(), key.size()});
    assert(!is_err(dec));
    assert(std::get<ByteVec>(dec) == plain);
}

void test_encrypt_empty_plaintext() {
    SecureBuffer key = ZethaCRYPT::generate_key();
    auto enc = ZethaCRYPT::encrypt({}, {key.data(), key.size()});
    assert(!is_err(enc));
    const auto& ev = std::get<EncryptedValue>(enc);
    assert(ev.plain_size == 0);

    auto dec = ZethaCRYPT::decrypt(ev, {key.data(), key.size()});
    assert(!is_err(dec));
    assert(std::get<ByteVec>(dec).empty());
}

void test_wrong_key_size_rejected() {
    const ByteVec plain = to_bytes("data");
    const ByteVec short_key(8, std::byte{0x01});

    auto enc = ZethaCRYPT::encrypt(plain, short_key);
    assert(is_err(enc));
    assert(std::get<Error>(enc).code == CryptErrc::KeySizeMismatch);
}

void test_decrypt_with_wrong_key_fails() {
    SecureBuffer key = ZethaCRYPT::generate_key();
    SecureBuffer other = ZethaCRYPT::generate_key();
    const ByteVec plain = to_bytes("secret");

    auto enc = ZethaCRYPT::encrypt(plain, {key.data(), key.size()});
    assert(!is_err(enc));

    auto dec = ZethaCRYPT::decrypt(
        std::get<EncryptedValue>(enc), {other.data(), other.size()});
    assert(is_err(dec));
    assert(std::get<Error>(dec).code == CryptErrc::AuthenticationFailed);
}

void test_tampered_ciphertext_fails() {
    SecureBuffer key = ZethaCRYPT::generate_key();
    const ByteVec plain = to_bytes("integrity check");

    auto enc = ZethaCRYPT::encrypt(plain, {key.data(), key.size()});
    assert(!is_err(enc));
    auto ev = std::get<EncryptedValue>(enc);
    ev.cipher[0] ^= std::byte{0xFF};

    auto dec = ZethaCRYPT::decrypt(ev, {key.data(), key.size()});
    assert(is_err(dec));
    assert(std::get<Error>(dec).code == CryptErrc::AuthenticationFailed);
}

void test_record_serialize_round_trip() {
    SecureBuffer key = ZethaCRYPT::generate_key();
    const ByteVec rec_key = to_bytes("record-key");
    const ByteVec plain = to_bytes("serialized payload");

    auto blob = ZethaCRYPT::encrypt_record(rec_key, plain, {key.data(), key.size()});
    assert(!is_err(blob));

    auto parsed = ZethaCRYPT::deserialize_record(std::get<ByteVec>(blob));
    assert(!is_err(parsed));
    const auto& rec = std::get<SerializedRecord>(parsed);
    assert(rec.key == rec_key);
    assert(rec.header.key_size == rec_key.size());

    auto dec = ZethaCRYPT::decrypt_record(
        std::get<ByteVec>(blob), rec_key, {key.data(), key.size()});
    assert(!is_err(dec));
    assert(std::get<ByteVec>(dec) == plain);
}

void test_record_wrong_expected_key_fails() {
    SecureBuffer key = ZethaCRYPT::generate_key();
    const ByteVec plain = to_bytes("payload");

    auto blob = ZethaCRYPT::encrypt_record(
        to_bytes("key-a"), plain, {key.data(), key.size()});
    assert(!is_err(blob));

    auto dec = ZethaCRYPT::decrypt_record(
        std::get<ByteVec>(blob), to_bytes("key-b"), {key.data(), key.size()});
    assert(is_err(dec));
    assert(std::get<Error>(dec).code == CryptErrc::NotFound);
}

void test_deserialize_rejects_truncated_buffer() {
    SecureBuffer key = ZethaCRYPT::generate_key();
    auto blob = ZethaCRYPT::encrypt_record(
        to_bytes("k"), to_bytes("v"), {key.data(), key.size()});
    assert(!is_err(blob));

    ByteVec truncated = std::get<ByteVec>(blob);
    truncated.resize(truncated.size() - 1);

    auto parsed = ZethaCRYPT::deserialize_record(truncated);
    assert(is_err(parsed));
    assert(std::get<Error>(parsed).code == CryptErrc::CorruptRecord);
}

void test_crypt_kv_store() {
    SecureBuffer key = ZethaCRYPT::generate_key();
    ZethaCryptKV kv(std::move(key));
    assert(kv.valid());

    assert(!is_err(kv.put("alpha", to_bytes("one"))));
    assert(!is_err(kv.put("beta", to_bytes("two"))));
    assert(kv.size() == 2);
    assert(kv.contains("alpha"));

    auto got = kv.get("alpha");
    assert(!is_err(got));
    assert(to_string(std::get<ByteVec>(got)) == "one");

    // Overwrite existing key.
    assert(!is_err(kv.put("alpha", to_bytes("uno"))));
    assert(kv.size() == 2);
    got = kv.get("alpha");
    assert(!is_err(got));
    assert(to_string(std::get<ByteVec>(got)) == "uno");

    assert(!is_err(kv.erase("alpha")));
    assert(!kv.contains("alpha"));
    assert(is_err(kv.get("alpha")));
    assert(is_err(kv.erase("alpha")));
}

void test_crypt_kv_invalid_master_key() {
    ZethaCryptKV kv(SecureBuffer(7));
    assert(!kv.valid());
    assert(is_err(kv.put("a", to_bytes("b"))));
    assert(is_err(kv.get("a")));
}

void test_key_id_deterministic() {
    const ByteVec k = to_bytes("some-key-material");
    const auto id1 = ZethaCRYPT::make_key_id(k);
    const auto id2 = ZethaCRYPT::make_key_id(k);
    assert(id1 == id2);
}

} // namespace

int main() {
    test_key_and_nonce_generation();
    test_encrypt_decrypt_round_trip();
    test_encrypt_empty_plaintext();
    test_wrong_key_size_rejected();
    test_decrypt_with_wrong_key_fails();
    test_tampered_ciphertext_fails();
    test_record_serialize_round_trip();
    test_record_wrong_expected_key_fails();
    test_deserialize_rejects_truncated_buffer();
    test_crypt_kv_store();
    test_crypt_kv_invalid_master_key();
    test_key_id_deterministic();
    return 0;
}
