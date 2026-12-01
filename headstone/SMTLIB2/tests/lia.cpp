// Standalone validation for smtlib2::ulira (unbounded QF_LIA). Built alone;
// does not depend on the rest of the library.
#include "smtlib2/unbounded_lia.hpp"
#include <cassert>
#include <cstdio>
#include <vector>

using namespace smtlib2;
using namespace smtlib2::ulira;

static Constraint C(std::vector<Integer> a, Integer c, Rel r) {
    return Constraint{std::move(a), c, r};
}

// A satisfiable assignment within [-R,R]^n by brute force (exact evaluator
// reused from check_model). Used as a small independent oracle.
static bool brute(const Problem& p, int R) {
    const std::size_t n = p.nvars;
    std::vector<long long> idx(n, 0);
    std::vector<long long> base(n, -R);
    std::vector<Integer> vals(n);
    long long total = 1;
    for (std::size_t i = 0; i < n; ++i) total *= (2 * R + 1);
    for (long long t = 0; t < total; ++t) {
        long long q = t;
        for (std::size_t i = 0; i < n; ++i) { vals[i] = Integer(base[i] + q % (2 * R + 1)); q /= (2 * R + 1); }
        if (check_model(p, Model{vals})) return true;
    }
    return false;
}

int main() {
    // ---- 1. Unbounded SAT: x > 1000000, with a validated large model ----
    {
        Problem p;
        p.nvars = 1;
        p.constraints.push_back(C({Integer(1)}, Integer(-1000000), Rel::gt)); // x - 1000000 > 0
        Result r = solve(p);
        assert(r.status == Status::sat);
        assert(check_model(p, r.model));
        assert(r.model.values.size() == 1);
        assert(r.model.values[0] > Integer(1000000)); // genuinely large model
        // Independent checker rejects a tampered model.
        Model bad = r.model; bad.values[0] = Integer(0);
        assert(!check_model(p, bad));
    }

    // ---- 2. Unbounded UNSAT: x > 3 AND x < 2 (rationally infeasible) ----
    {
        Problem p;
        p.nvars = 1;
        p.constraints.push_back(C({Integer(1)}, Integer(-3), Rel::gt)); // x > 3
        p.constraints.push_back(C({Integer(1)}, Integer(-2), Rel::lt)); // x < 2
        Result r = solve(p);
        assert(r.status == Status::unsat);
        assert(check_certificate(p, r.certificate));
        // Tampering the certificate must be rejected by the independent checker.
        Certificate tampered = r.certificate;
        if (!tampered.nodes.empty()) {
            // flip one Farkas multiplier's sign / drop a node -> reject
            Certificate t2 = r.certificate;
            t2.nodes.clear();
            assert(!check_certificate(p, t2));
            // shrink the box -> reject
            Certificate t3 = r.certificate; t3.box = Integer(3);
            assert(!check_certificate(p, t3));
            // corrupt a leaf multiplier -> reject (negatives disallowed)
            for (auto& nd : tampered.nodes)
                if (nd.leaf && !nd.farkas.empty()) { nd.farkas[0] = Integer(-1); break; }
            assert(!check_certificate(p, tampered));
        }
    }

    // ---- 2b. Large forced model must not be cut off by the box ----
    {
        Problem p;
        p.nvars = 1;
        p.constraints.push_back(C({Integer(1)}, Integer(-500000000), Rel::eq)); // x = 5*10^8
        Result r = solve(p);
        assert(r.status == Status::sat);
        assert(check_model(p, r.model));
        assert(r.model.values[0] == Integer(500000000));
    }

    // ---- 2bb. Only an upper bound -> SAT (model may be a large negative int) ----
    {
        Problem p; p.nvars = 1;
        p.constraints.push_back(C({Integer(1)}, Integer(-5), Rel::le)); // x <= 5
        Result r = solve(p);
        assert(r.status == Status::sat && check_model(p, r.model));
        assert(r.model.values[0] <= Integer(5));
    }

    // ---- 2c. Strict inequalities: x>5 AND x<7 -> x=6 SAT; x<6 -> UNSAT ----
    {
        Problem satp; satp.nvars = 1;
        satp.constraints.push_back(C({Integer(1)}, Integer(-5), Rel::gt));
        satp.constraints.push_back(C({Integer(1)}, Integer(-7), Rel::lt));
        Result a = solve(satp);
        assert(a.status == Status::sat && check_model(satp, a.model));
        assert(a.model.values[0] == Integer(6));

        Problem up; up.nvars = 1;
        up.constraints.push_back(C({Integer(1)}, Integer(-5), Rel::gt));
        up.constraints.push_back(C({Integer(1)}, Integer(-6), Rel::lt));
        Result b = solve(up);
        assert(b.status == Status::unsat && check_certificate(up, b.certificate));
    }

    // ---- 3. Multi-variable SAT ----
    {
        Problem p;
        p.nvars = 2;
        p.constraints.push_back(C({Integer(1), Integer(-1)}, Integer(-2), Rel::ge)); // x - y >= 2
        p.constraints.push_back(C({Integer(0), Integer(1)}, Integer(-3), Rel::ge));  // y >= 3
        p.constraints.push_back(C({Integer(1), Integer(1)}, Integer(-20), Rel::le)); // x + y <= 20
        Result r = solve(p);
        assert(r.status == Status::sat);
        assert(check_model(p, r.model));
    }

    // ---- 4. Multi-variable UNSAT (rational contradiction) ----
    {
        Problem p;
        p.nvars = 2;
        p.constraints.push_back(C({Integer(1), Integer(0)}, Integer(-5), Rel::ge)); // x >= 5
        p.constraints.push_back(C({Integer(0), Integer(1)}, Integer(-5), Rel::ge)); // y >= 5
        p.constraints.push_back(C({Integer(1), Integer(1)}, Integer(-9), Rel::le)); // x + y <= 9
        Result r = solve(p);
        assert(r.status == Status::unsat);
        assert(check_certificate(p, r.certificate));
    }

    // ---- 5. Integrality-gap UNSAT: 2x = 1 (rationally feasible at x=1/2) ----
    {
        Problem p;
        p.nvars = 1;
        p.constraints.push_back(C({Integer(2)}, Integer(-1), Rel::eq)); // 2x - 1 = 0
        Result r = solve(p);
        assert(r.status == Status::unsat);
        assert(check_certificate(p, r.certificate));
        assert(!r.certificate.nodes.empty());
        // A branch-tree refutation has at least one internal node.
        bool internal = false;
        for (const auto& nd : r.certificate.nodes) if (!nd.leaf) internal = true;
        assert(internal);
    }

    // ---- 6. Budget exhaustion -> unknown, NEVER unsat ----
    {
        Problem p;
        p.nvars = 1;
        p.constraints.push_back(C({Integer(2)}, Integer(-1), Rel::eq));
        Result r = solve(p, /*max_work=*/0);
        assert(r.status == Status::unknown);
        assert(r.status != Status::unsat);
    }

    // ---- 7. Deterministic differential against a brute-force oracle ----
    // Every generated problem is explicitly bounded to [-10,10]^n, so the
    // brute-force status is exact. solve must agree (sat/unsat) and produce a
    // validated model or a checkable certificate.
    {
        unsigned long long seed = 0x9e3779b97f4a7c15ULL;
        auto next = [&](int m) { seed = seed * 6364136223846793005ULL + 1442695040888963407ULL; return int((seed >> 33) % (unsigned)m); };
        int satN = 0, unsatN = 0;
        for (int t = 0; t < 240; ++t) {
            const std::size_t n = 1 + next(2);
            Problem p; p.nvars = n;
            // explicit bounding constraints make brute force exact
            for (std::size_t j = 0; j < n; ++j) {
                std::vector<Integer> a(n, Integer(0)); a[j] = Integer(1);
                p.constraints.push_back(C(a, Integer(10), Rel::ge));    // x_j + 10 >= 0  => x_j >= -10
                std::vector<Integer> b(n, Integer(0)); b[j] = Integer(1);
                p.constraints.push_back(C(b, Integer(-10), Rel::le));   // x_j - 10 <= 0  => x_j <= 10
            }
            const int k = 1 + next(4);
            for (int q = 0; q < k; ++q) {
                std::vector<Integer> a(n);
                for (std::size_t j = 0; j < n; ++j) a[j] = Integer(next(9) - 4); // -4..4
                Integer c(next(25) - 12);
                Rel r = static_cast<Rel>(next(5));
                p.constraints.push_back(C(std::move(a), c, r));
            }
            const bool oracle = brute(p, 10);
            Result r = solve(p);
            assert(r.status != Status::unknown); // small problems must be decided
            if (oracle) {
                assert(r.status == Status::sat);
                assert(check_model(p, r.model));
                ++satN;
            } else {
                assert(r.status == Status::unsat);
                assert(check_certificate(p, r.certificate));
                ++unsatN;
            }
        }
        std::printf("differential: %d sat, %d unsat agreed with brute force\n", satN, unsatN);
    }

    std::puts("ulira: all checks passed");
    return 0;
}
