#include "ZethaCRYPT.hpp"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using zetha::crypt::CryptErrc;
using zetha::crypt::EncryptedValue;
using zetha::crypt::Error;
using zetha::crypt::Expected;
using zetha::crypt::SecureBuffer;
using zetha::crypt::ZethaCRYPT;
using ByteVec = ZethaCRYPT::ByteVec;

enum class ExitCode : int {
    Ok = 0,
    Usage = 2,
    Crypto = 10,
    Io = 11,
};

void print_usage();

[[noreturn]] void usage_error(std::string_view msg) {
    std::cerr << "zetha-crypt: " << msg << '\n';
    print_usage();
    std::exit(static_cast<int>(ExitCode::Usage));
}

void print_usage() {
    std::cout <<
        "zetha-crypt -- symmetric encryption tool (xsalsa20poly1305 secretbox)\n"
        "\n"
        "Usage:\n"
        "  zetha-crypt genkey --output <file>\n"
        "      Generate a random " << zetha::crypt::CRYPT_KEY_BYTES << "-byte master key.\n"
        "\n"
        "  zetha-crypt encrypt --key <keyfile> [--input <file>] [--output <file>]\n"
        "      Encrypt plaintext (stdin or --input) to a ZCRY record (stdout or --output).\n"
        "\n"
        "  zetha-crypt decrypt --key <keyfile> [--input <file>] [--output <file>]\n"
        "      Decrypt a ZCRY record back to plaintext.\n"
        "\n"
        "  zetha-crypt info [--input <file>]\n"
        "      Print header information about a ZCRY record.\n";
}

std::vector<std::string> args_to_vector(int argc, char** argv) {
    std::vector<std::string> out;
    for (int i = 1; i < argc; ++i) out.emplace_back(argv[i]);
    return out;
}

std::optional<std::string> take_flag(std::vector<std::string>& args, std::string_view flag) {
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == flag && i + 1 < args.size()) {
            std::string value = args[i + 1];
            args.erase(args.begin() + static_cast<std::ptrdiff_t>(i),
                       args.begin() + static_cast<std::ptrdiff_t>(i + 2));
            return value;
        }
    }
    return std::nullopt;
}

ByteVec read_stream(std::istream& in) {
    std::string s{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    ByteVec out(s.size());
    if (!s.empty()) {
        std::memcpy(out.data(), s.data(), s.size());
    }
    return out;
}

ByteVec read_input(const std::optional<std::string>& path) {
    if (path) {
        std::ifstream f(*path, std::ios::binary);
        if (!f) {
            std::cerr << "zetha-crypt: cannot open input file: " << *path << '\n';
            std::exit(static_cast<int>(ExitCode::Io));
        }
        return read_stream(f);
    }
    return read_stream(std::cin);
}

void write_output(const std::optional<std::string>& path, const ByteVec& data) {
    if (path) {
        std::ofstream f(*path, std::ios::binary | std::ios::trunc);
        if (!f) {
            std::cerr << "zetha-crypt: cannot open output file: " << *path << '\n';
            std::exit(static_cast<int>(ExitCode::Io));
        }
        if (!data.empty()) {
            f.write(reinterpret_cast<const char*>(data.data()),
                    static_cast<std::streamsize>(data.size()));
        }
    } else {
        if (!data.empty()) {
            std::cout.write(reinterpret_cast<const char*>(data.data()),
                            static_cast<std::streamsize>(data.size()));
        }
    }
}

SecureBuffer load_key(const std::optional<std::string>& key_path) {
    if (!key_path) {
        usage_error("--key <keyfile> is required");
    }
    std::ifstream f(*key_path, std::ios::binary);
    if (!f) {
        std::cerr << "zetha-crypt: cannot open key file: " << *key_path << '\n';
        std::exit(static_cast<int>(ExitCode::Io));
    }
    ByteVec raw = read_stream(f);
    if (raw.size() != zetha::crypt::CRYPT_KEY_BYTES) {
        std::cerr << "zetha-crypt: key file must be exactly "
                  << zetha::crypt::CRYPT_KEY_BYTES << " bytes, got "
                  << raw.size() << '\n';
        std::exit(static_cast<int>(ExitCode::Usage));
    }
    SecureBuffer key(raw.size());
    std::memcpy(key.data(), raw.data(), raw.size());
    return key;
}

template <class T>
bool holds_error(const std::variant<T, Error>& v) {
    return std::holds_alternative<Error>(v);
}

void report_error(const Error& err) {
    std::cerr << "zetha-crypt: " << err.message << '\n';
}

int cmd_genkey(std::vector<std::string> args) {
    const auto output = take_flag(args, "--output");
    if (!args.empty()) usage_error("unexpected argument: " + args.front());

    SecureBuffer key = ZethaCRYPT::generate_key();
    ByteVec raw(key.size());
    std::memcpy(raw.data(), key.data(), key.size());
    write_output(output, raw);
    return static_cast<int>(ExitCode::Ok);
}

int cmd_encrypt(std::vector<std::string> args) {
    const auto key_path = take_flag(args, "--key");
    const auto input = take_flag(args, "--input");
    const auto output = take_flag(args, "--output");
    if (!args.empty()) usage_error("unexpected argument: " + args.front());

    SecureBuffer key = load_key(key_path);
    ByteVec plain = read_input(input);

    // The record key is the input file name (or "stdin"); it is stored
    // inside the record so it can be verified on decrypt.
    const std::string rec_key = input ? *input : "stdin";
    std::span<const std::byte> rec_key_span{
        reinterpret_cast<const std::byte*>(rec_key.data()), rec_key.size()};

    auto res = ZethaCRYPT::encrypt_record(
        rec_key_span, plain,
        std::span<const std::byte>(key.data(), key.size()));
    if (holds_error(res)) {
        report_error(std::get<Error>(res));
        return static_cast<int>(ExitCode::Crypto);
    }
    write_output(output, std::get<ByteVec>(res));
    return static_cast<int>(ExitCode::Ok);
}

int cmd_decrypt(std::vector<std::string> args) {
    const auto key_path = take_flag(args, "--key");
    const auto input = take_flag(args, "--input");
    const auto output = take_flag(args, "--output");
    if (!args.empty()) usage_error("unexpected argument: " + args.front());

    SecureBuffer key = load_key(key_path);
    ByteVec record = read_input(input);

    const std::string rec_key = input ? *input : "stdin";
    std::span<const std::byte> rec_key_span{
        reinterpret_cast<const std::byte*>(rec_key.data()), rec_key.size()};

    auto res = ZethaCRYPT::decrypt_record(
        record, rec_key_span,
        std::span<const std::byte>(key.data(), key.size()));
    if (holds_error(res)) {
        report_error(std::get<Error>(res));
        return static_cast<int>(ExitCode::Crypto);
    }
    write_output(output, std::get<ByteVec>(res));
    return static_cast<int>(ExitCode::Ok);
}

int cmd_info(std::vector<std::string> args) {
    const auto input = take_flag(args, "--input");
    if (!args.empty()) usage_error("unexpected argument: " + args.front());

    ByteVec record = read_input(input);
    auto parsed = ZethaCRYPT::deserialize_record(record);
    if (holds_error(parsed)) {
        report_error(std::get<Error>(parsed));
        return static_cast<int>(ExitCode::Crypto);
    }
    const auto& rec = std::get<zetha::crypt::SerializedRecord>(parsed);
    std::cout << "key_size:              " << rec.header.key_size << '\n'
              << "value_size_plaintext:  " << rec.header.value_size_plaintext << '\n'
              << "value_size_ciphertext: " << rec.header.value_size_ciphertext << '\n'
              << "key_id:                ";
    for (std::byte b : rec.header.key_id) {
        static const char* hex = "0123456789abcdef";
        const auto v = static_cast<unsigned char>(b);
        std::cout << hex[v >> 4] << hex[v & 0xF];
    }
    std::cout << '\n';
    return static_cast<int>(ExitCode::Ok);
}

int run_cli(std::vector<std::string> args) {
    if (args.empty() || args[0] == "--help" || args[0] == "-h") {
        print_usage();
        return static_cast<int>(ExitCode::Ok);
    }
    const std::string cmd = args.front();
    args.erase(args.begin());
    try {
        if (cmd == "genkey")  return cmd_genkey(std::move(args));
        if (cmd == "encrypt") return cmd_encrypt(std::move(args));
        if (cmd == "decrypt") return cmd_decrypt(std::move(args));
        if (cmd == "info")    return cmd_info(std::move(args));
        std::cerr << "zetha-crypt: unknown command: " << cmd << '\n';
        print_usage();
        return static_cast<int>(ExitCode::Usage);
    } catch (const std::exception& ex) {
        std::cerr << "zetha-crypt: " << ex.what() << '\n';
        return static_cast<int>(ExitCode::Crypto);
    }
}

} // namespace

int main(int argc, char** argv) {
    return run_cli(args_to_vector(argc, argv));
}
