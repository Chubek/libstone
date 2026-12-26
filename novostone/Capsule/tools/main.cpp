#include <capsule/reference.hpp>
#include <iostream>
#include <charconv>
#include <fstream>
#include <sstream>

namespace {
using namespace capsule;
std::uint64_t number(std::string_view x){std::uint64_t v=0;auto p=std::from_chars(x.data(),x.data()+x.size(),v);if(x.empty()||p.ec!=std::errc{}||p.ptr!=x.data()+x.size())throw Error("expected unsigned integer");return v;}
void usage(){std::cerr<<"Capsule 0.1.0\n"
"  capsule compile STORE SOURCE [--revision N] [--seed N] [--profile EPOCH fold|retain]\n"
"                              [--semantic] [--allow-bounded] [--metrics FILE]\n"
"  capsule inspect STORE CAPSULE\n  capsule verify STORE CAPSULE\n  capsule replay STORE CAPSULE\n"
"  capsule diff STORE A B\n  capsule pack STORE CAPSULE FILE\n  capsule unpack STORE FILE\n"
"  capsule put STORE FILE\n  capsule get STORE DIGEST FILE\n  capsule eval STORE IR [UNSIGNED-INPUTS...]\n";}
Digest executable(Store& store) {
    // Open the kernel's reference directly so replacing or unlinking the
    // executable's original path cannot change the pinned identity.
    std::ifstream file("/proc/self/exe", std::ios::binary);
    if (!file) throw Error("cannot open running executable");

    Bytes bytes;
    char buffer[8192];
    while (file.read(buffer, sizeof buffer) || file.gcount() != 0) {
        const auto count = static_cast<std::size_t>(file.gcount());
        if (count > max_blob - bytes.size()) throw Error("executable exceeds blob limit");
        bytes.append(buffer, count);
    }
    if (!file.eof() || file.bad()) throw Error("cannot read running executable");
    return store.put(bytes);
}

bool valid_command(std::string_view command, int argc) {
    if (command == "compile" || command == "eval") return argc >= 4;
    if (command == "diff" || command == "pack" || command == "get") return argc == 5;
    return argc == 4 && (command == "inspect" || command == "verify" ||
                         command == "replay" || command == "unpack" || command == "put");
}

void compile(int argc, char** argv) {
    reference::Options options;
    std::string metrics;
    for (int i = 4; i < argc; ++i) {
        std::string_view option = argv[i];
        auto argument = [&]() -> std::string_view {
            if (++i >= argc) throw Error("missing option argument");
            return argv[i];
        };
        if (option == "--revision") {
            options.revision = number(argument());
        } else if (option == "--seed") {
            options.seed = number(argument());
        } else if (option == "--profile") {
            options.profile_epoch = number(argument());
            options.profile = argument();
            if (options.profile != "fold" && options.profile != "retain") throw Error("unknown profile");
        } else if (option == "--semantic") {
            options.reproducibility = Reproducibility::Semantic;
        } else if (option == "--allow-bounded") {
            options.allow_bounded = true;
        } else if (option == "--metrics") {
            metrics = argument();
        } else {
            throw Error("unknown option: " + std::string(option));
        }
    }

    auto source = read_file(argv[3], 65536);
    Store store(argv[2]);
    auto exe = executable(store);
    auto recipe = reference::recipe(store, source, exe, options);
    auto registry = reference::registry(store, exe);
    auto result = run(store, registry, recipe);
    auto id = save(store, result.manifest);
    if (!metrics.empty()) {
        std::ostringstream out;
        out << "capsule,stage,compiler_elapsed_ns,input_bytes,candidate_bytes\n";
        for (const auto& measurement : result.measurements) {
            out << id << ',' << measurement.stage << ',' << measurement.elapsed_ns << ','
                << measurement.input_bytes << ',' << measurement.candidate_bytes << '\n';
        }
        write_file(metrics, out.str());
    }
    std::cout << id << '\n';
}
}
int main(int argc,char** argv){using namespace capsule;try{if(argc==2&&(std::string_view(argv[1])=="--help"||std::string_view(argv[1])=="help")){usage();return 0;}if(argc<2||!valid_command(argv[1],argc)){usage();return 2;}std::string_view cmd=argv[1];
    if (cmd == "compile") {
        compile(argc, argv);
        return 0;
    }
    Store s(argv[2]);
    if(cmd=="inspect"){std::cout<<inspect(load(s,argv[3]));return 0;}
    if(cmd=="verify"){(void)load(s,argv[3]);std::cout<<"integrity valid (not semantic validation)\n";return 0;}
    if(cmd=="replay"){auto reg=reference::registry(s,executable(s));auto v=replay(s,reg,argv[3]);std::cout<<v.replayed<<'\n'<<v.reason<<'\n';return v.matched?0:1;}
    if(cmd=="diff"){std::cout<<diff(load(s,argv[3]),load(s,argv[4]));return 0;}
    if(cmd=="pack"){write_file(argv[4],pack(s,argv[3]));return 0;}
    if(cmd=="unpack"){std::cout<<unpack(s,read_file(argv[3],max_bundle))<<'\n';return 0;}
    if(cmd=="put"){std::cout<<s.put(read_file(argv[3]))<<'\n';return 0;}
    if(cmd=="get"){write_file(argv[4],s.get(argv[3]));return 0;}
    if(cmd=="eval"){std::vector<std::uint32_t> args;for(int i=4;i<argc;++i){auto n=number(argv[i]);if(n>UINT32_MAX)throw Error("argument out of range");args.push_back(std::uint32_t(n));}std::cout<<reference::evaluate(s.get(argv[3]),args)<<'\n';return 0;}
    usage();return 2;
}catch(const std::exception& e){std::cerr<<"capsule: "<<e.what()<<'\n';return 1;}}
