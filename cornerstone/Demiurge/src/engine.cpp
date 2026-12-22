// The compiler emits a MuLL program with a typed sketch and example sets.
#include "libdsl/LibDSL.hpp"
#include "libsynth/ComponentSynth.hpp"
#include "libsynth/SequenceSynth.hpp"
#include "libsynth/BottomUpEnumeration.hpp"
#include <iostream>

namespace syn = libstone::firestone::synth;
using V = mull::Value;
using Slots = std::vector<std::size_t>;

static std::size_t index_of(const V& v) {
    auto x = v.number();
    if (x < 0 || x > 10000000 || x != std::floor(x))
        throw std::runtime_error("invalid index or budget");
    return static_cast<std::size_t>(x);
}

static syn::Budget bounds(const V& limit) {
    return {100000, index_of(limit), 100000, 10000000, 0};
}

template<class T> static T witness(const syn::Outcome<T>& r) {
    if (!r.candidate)
        throw std::runtime_error(r.status == syn::SearchStatus::Limit
            ? "synthesis budget exhausted" : r.diagnostic);
    return *r.candidate;
}

// Each row is [result type, [[expected type, requested slot or nil], ...]].
// Restrict domains before multiplying them. MuLL controls compatibility.
static V wire(const V::List& a) {
    const auto& rows = a.at(0).list();
    Slots arity;
    std::vector<Slots> domains;
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& ports = rows[i].list().at(1).list();
        arity.push_back(ports.size());
        for (const auto& port : ports) {
            const auto& p = port.list();
            Slots choices;
            auto add = [&](size_t j) {
                if (j < i && a.at(1).call({p.at(0), rows[j].list().at(0)}).truth())
                    choices.push_back(j);
            };
            if (p.at(1).truth()) add(index_of(p.at(1)));
            else for (size_t j = i; j; --j) add(j-1);
            if (choices.empty())
                throw std::runtime_error("no compatible input at slot " + std::to_string(i));
            domains.push_back(std::move(choices));
        }
    }
    auto r = syn::components::synthesize(0, arity, domains,
        [](auto,auto,auto){ return true; },
        [&](auto slots) {
            V::List args;
            for (auto s : slots) args.emplace_back(double(s));
            return a.at(2).call({V(args)}).truth();
        }, bounds(a.at(3)));
    auto slots = witness(r);
    std::cout << "wire " << r.trace.candidates;
    for (auto s : slots) std::cout << ' ' << s;
    std::cout << '\n';
    return true;
}

// Small integer training domain keeps arithmetic exact in both backends.
static V learn(const V::List& a) {
    using N = long long;
    std::vector<std::pair<std::vector<N>,N>> rows;
    for (const auto& row : a.at(0).list()) {
        auto& [xs, y] = rows.emplace_back();
        auto integer = [](const V& v, double bound) {
            double n = v.number();
            if (std::abs(n)>bound || std::floor(n)!=n)
                throw std::runtime_error("example outside integer domain");
            return N(n);
        };
        for (const auto& x : row.list().at(0).list())
            xs.push_back(integer(x, 100000));
        if (xs.size()>10000) throw std::runtime_error("example too long");
        y = integer(row.list().at(1), 1e14);
    }
    if (rows.empty()) throw std::runtime_error("missing examples");
    auto r = syn::sequences::infer(rows, N(0), 5, 4, 2,
        [](size_t f, N x) {
            return f==0 || (f==1 && x>0) || (f==2 && x<0) ||
                   (f==3 && x%2==0) || (f==4 && x%2!=0);
        },
        [](size_t m, N x) { return m==0 ? x : m==1 ? x*x : m==2 ? std::abs(x) : -x; },
        [](size_t h, N acc, N x) { return acc + (h ? 1 : x); },
        std::equal_to<N>{}, bounds(a.at(1)));
    auto p = witness(r);
    std::cout << "learn " << r.trace.candidates << ' ' << p.filter << ' '
              << p.map << ' ' << p.fold << '\n';
    return true;
}

// Type is a sufficient search identity here: all transitions are unary
// and the only acceptance criterion is reaching the destination type.
static V derive(const V::List& a) {
    struct Path { std::string type; Slots steps; };
    const auto& edges = a.at(2).list();
    const Path start{a.at(0).string(), {}};
    auto r = syn::enumeration::first<Path>(std::span(&start, 1),
        [](const Path& p) { return p.steps.size(); },
        [&](const Path& p) {
            std::vector<Path> next;
            for (size_t j = 0; j < edges.size(); ++j) {
                const auto& edge = edges[j].list();
                if (a.at(3).call({edge.at(0), V(p.type)}).truth()) {
                    Path q{edge.at(1).string(), p.steps};
                    q.steps.push_back(j);
                    next.push_back(std::move(q));
                }
            }
            return next;
        },
        [&](const Path& p) { return p.type == a.at(1).string(); },
        bounds(a.at(4)),
        [](const Path& p) { return std::hash<std::string>{}(p.type); },
        [](const Path& l, const Path& r) { return l.type == r.type; });
    auto path = witness(r);
    std::cout << "derive " << r.trace.candidates;
    for (auto i : path.steps) std::cout << ' ' << i;
    std::cout << '\n';
    return true;
}

int main() try {
    mull::Runtime vm;
    vm.define("Wire", V::Native(wire));
    vm.define("Derive", V::Native(derive));
    vm.define("Learn", V::Native(learn));
    std::string source{std::istreambuf_iterator<char>(std::cin), {}};
    vm.run(source, "demiurge.mull");
} catch (const std::exception& e) {
    std::cerr << "Demiurge: " << e.what() << '\n';
    return 1;
}
