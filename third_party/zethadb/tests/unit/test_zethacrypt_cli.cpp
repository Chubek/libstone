// End-to-end test for the zetha-crypt CLI binary.
// Requires ZETHA_CRYPT_BIN to point at the built executable.

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace {

namespace fs = std::filesystem;

std::string read_file(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

int run(const std::string& cmd) {
    return std::system(cmd.c_str());
}

} // namespace

int main() {
    const char* bin_env = std::getenv("ZETHA_CRYPT_BIN");
    assert(bin_env != nullptr);
    const std::string bin = bin_env;

    const fs::path dir = fs::temp_directory_path() / "zethacrypt_cli_test";
    fs::remove_all(dir);
    fs::create_directories(dir);

    const auto key = dir / "key.bin";
    const auto plain = dir / "plain.txt";
    const auto cipher = dir / "cipher.zcry";
    const auto out = dir / "out.txt";

    // genkey produces a key of the expected size.
    assert(run(bin + " genkey --output " + key.string()) == 0);
    assert(fs::file_size(key) == 32);

    // encrypt -> decrypt round trip (pipe mode, record key "stdin").
    {
        std::ofstream(plain) << "zetha cli round trip";
        const std::string enc_cmd =
            bin + " encrypt --key " + key.string() +
            " < " + plain.string() + " > " + cipher.string();
        assert(run(enc_cmd) == 0);
        assert(fs::file_size(cipher) > fs::file_size(plain));

        const std::string dec_cmd =
            bin + " decrypt --key " + key.string() +
            " < " + cipher.string() + " > " + out.string();
        assert(run(dec_cmd) == 0);
        assert(read_file(out) == read_file(plain));
    }

    // info prints header fields for a valid record.
    {
        const std::string info_cmd =
            bin + " info --input " + cipher.string() + " > " + (dir / "info.txt").string();
        assert(run(info_cmd) == 0);
        const std::string info = read_file(dir / "info.txt");
        assert(info.find("key_size:") != std::string::npos);
        assert(info.find("value_size_plaintext:") != std::string::npos);
        assert(info.find("key_id:") != std::string::npos);
    }

    // decrypt with a different key must fail with a non-zero exit code.
    {
        const auto other_key = dir / "other.bin";
        assert(run(bin + " genkey --output " + other_key.string()) == 0);
        const std::string dec_cmd =
            bin + " decrypt --key " + other_key.string() +
            " < " + cipher.string() + " > " + (dir / "bad.txt").string() + " 2>/dev/null";
        assert(run(dec_cmd) != 0);
    }

    // tampered ciphertext must fail authentication.
    {
        std::string tampered = read_file(cipher);
        tampered.back() ^= 0x01;
        const auto tampered_path = dir / "tampered.zcry";
        std::ofstream(tampered_path, std::ios::binary) << tampered;
        const std::string dec_cmd =
            bin + " decrypt --key " + key.string() +
            " < " + tampered_path.string() + " > /dev/null 2>/dev/null";
        assert(run(dec_cmd) != 0);
    }

    // a key file of the wrong size is rejected.
    {
        const auto bad_key = dir / "badkey.bin";
        std::ofstream(bad_key, std::ios::binary) << "short";
        const std::string enc_cmd =
            bin + " encrypt --key " + bad_key.string() +
            " < " + plain.string() + " > /dev/null 2>/dev/null";
        assert(run(enc_cmd) != 0);
    }

    // unknown command exits with usage error.
    assert(run(bin + " frobnicate 2>/dev/null") != 0);

    fs::remove_all(dir);
    return 0;
}
