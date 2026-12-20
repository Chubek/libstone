#include "typus_embed.hpp"
#include <iostream>

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    try {
        typus_embed::Session session(argv[1]);
        session.load_source("module Logic\ntheorem id(P : Prop) : P -> P = lambda p : P => p");
        if (session.request(R"({"version":1,"op":"verify","args":{"expression":"id","expected":"forall P : Prop. P -> P"}})") != "true")
            return 1;
        session.verify("id", "forall P : Prop. P -> P");
        if (session.infer("True") != "\"Bool\"") return 1;
        typus_embed::Session moved(std::move(session));
        if (moved.request(R"({"version":1,"op":"infer","args":{"expression":"True"}})") != "\"Bool\"")
            return 1;
        try {
            moved.request(R"({"version":1,"op":"infer","args":{"expression":"missing"}})");
            return 1;
        } catch (const std::runtime_error&) {}
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
