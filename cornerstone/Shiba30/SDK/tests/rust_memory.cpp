#include <shiba30/rust_memory.hpp>
#include <shiba30/rust_memory_diagnostics.hpp>

#include <algorithm>
#include <cassert>

using namespace shiba30::rust_memory;

static bool reported(const std::vector<issue> &issues, id block, id event, error code,
                     id target, id loan = none) {
    return std::ranges::find(issues, issue{{block, event}, code, target, loan}) != issues.end();
}

static void ownership() {
    using enum operation;
    body fields{
        {{.writable = true}, {.parent = 0, .writable = true},
         {.parent = 0, .copyable = true, .writable = true}},
        {}, {{{{move, 1}, {read, 0}, {drop, 2}, {read, 2}, {write, 1}, {read, 0}}, {}}},
        {0}};
    auto issues = analyze(fields);
    assert(issues.size() == 1 && reported(issues, 0, 1, error::uninitialized, 0));

    fields.places[0].has_drop = true;
    issues = analyze(fields);
    assert(issues.size() == 1 && reported(issues, 0, 0, error::partial_move_of_drop, 1));

    fields.places[0].has_drop = false;
    fields.places[1].writable = false;
    fields.loans = {{1}};
    fields.blocks = {{{{write, 1}, {borrow_mut, 1, 0}}, {}}};
    issues = analyze(fields);
    assert(issues.size() == 2 && reported(issues, 0, 0, error::immutable, 1) &&
           reported(issues, 0, 1, error::immutable, 1, 0));

    body immutable{{{}}, {}, {{{}, {1, 2}}, {{{write, 0}, {move, 0}}, {2}},
                               {{{write, 0}, {storage_dead, 0}, {read, 0},
                                 {storage_live, 0}, {write, 0}, {read, 0}}, {}}}, {}};
    issues = analyze(immutable);
    assert(issues.size() == 2 && reported(issues, 2, 0, error::immutable, 0) &&
           reported(issues, 2, 2, error::uninitialized, 0));

    body loop{{{.writable = true}}, {}, {{{{read, 0}, {move, 0}}, {0}}}, {0}};
    issues = analyze(loop);
    assert(issues.size() == 2 && reported(issues, 0, 0, error::uninitialized, 0));
}

static void borrows() {
    using enum operation;
    body ir{
        {{.writable = true}, {.parent = 0, .writable = true}, {.parent = 0, .writable = true}},
        {{1}, {2}, {1, 0}},
        {{{{borrow_mut, 1, 0}, {borrow_mut, 2, 1}, {borrow_shared, 1, 2},
           {use_mut, 2, 1}, {use_mut, 1, 0}, {use_shared, 1, 2},
           {use_mut, 1, 0}, {write, 0}}, {}}},
        {0}};
    auto issues = analyze(ir);
    assert(issues.size() == 1 && reported(issues, 0, 4, error::loan_conflict, 1, 2));

    ir.blocks[0].events[5].op = use_mut;
    issues = analyze(ir);
    assert(issues.size() == 2 && reported(issues, 0, 5, error::shared_write, 1, 2));

    body branched{
        {{.writable = true}}, {{0}},
        {{{}, {1, 2}}, {{{borrow_shared, 0, 0}}, {3}}, {{}, {3}},
         {{{write, 0}, {use_shared, none, 0}}, {}}, {{{storage_dead, 0}}, {3}}}, {0}};
    issues = analyze(branched);
    assert(issues.size() == 2 && reported(issues, 3, 0, error::loan_conflict, 0, 0) &&
           reported(issues, 3, 1, error::loan_not_available, 0, 0));

    body dead{{{.writable = true}}, {{0}},
              {{{{borrow_shared, 0, 0}, {storage_dead, 0}, {use_shared, none, 0}}, {}}}, {0}};
    issues = analyze(dead);
    assert(issues.size() == 3 && reported(issues, 0, 1, error::loan_conflict, 0, 0) &&
           reported(issues, 0, 2, error::loan_not_available, 0, 0) &&
           reported(issues, 0, 2, error::uninitialized, 0, 0));

    body loop{{{.writable = true}}, {{0}},
              {{{{borrow_mut, 0, 0}}, {1}}, {{{use_mut, none, 0}}, {0}}}, {0}};
    assert(analyze(loop).empty());
}

static void escaping_and_validation() {
    using enum operation;
    body ir{{{.writable = true}}, {{0}, {0, 0}},
            {{{{borrow_mut, 0, 0}, {borrow_shared, 0, 1}, {escape, none, 1}}, {}}}, {0}};
    auto issues = analyze(ir);
    assert(issues.size() == 1 && reported(issues, 0, 2, error::escaping_local, 0, 1));
    const auto diagnostic = to_diagnostic(issues.front(), {"example.rs", 10, 20});
    assert(diagnostic.level == shiba30::severity::failure &&
           diagnostic.code == "rust-memory.escaping-local" && diagnostic.range.begin == 10);

    ir.places[0].can_escape = true;
    assert(analyze(ir).empty());
    ir.blocks[0].events.push_back({escape, none, 0});
    issues = analyze(ir);
    assert(issues.size() == 1 && reported(issues, 0, 3, error::loan_conflict, 0, 1));

    ir.loans.pop_back();
    ir.blocks[0].events = {{borrow_mut, 0, 0}, {escape, none, 0}, {escape, none, 0}};
    issues = analyze(ir);
    assert(issues.size() == 1 && reported(issues, 0, 2, error::loan_conflict, 0, 0));
    ir.blocks[0].events.back() = {read, 0};
    issues = analyze(ir);
    assert(issues.size() == 1 && reported(issues, 0, 2, error::invalid_body, 0));

    ir.blocks.push_back({{}, {7}});
    ir.blocks[0].events.pop_back();
    issues = analyze(ir);
    assert(issues.size() == 1 && reported(issues, 1, none, error::invalid_body, none));
    ir.blocks.pop_back();
    ir.places[0].parent = 0;
    assert(analyze(ir).front().code == error::invalid_body);
}

int main() {
    ownership();
    borrows();
    escaping_and_validation();
}
