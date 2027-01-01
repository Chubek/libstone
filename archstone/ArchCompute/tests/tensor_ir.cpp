#include <archcompute/tensor_ir.hpp>
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>

namespace ti = archcompute::tensor_ir;
using namespace archcompute;

void check(bool condition) {
    if (!condition) throw std::runtime_error("tensor test failed");
}
template<class F> void rejects(F f) {
    try { f(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("expected rejection");
}

void test_axis_reductions(std::mt19937& rng) {
    for (const auto& shape : {ti::Shape{{2, 3, 5}}, ti::Shape{{1, 4, 2}}, ti::Shape{{3, 1, 1}}}) {
        const auto planes = shape.extents[0], rows = shape.extents[1], cols = shape.extents[2];
        const auto col_stride = planes + 2;
        const auto row_stride = cols * col_stride + 1;
        ti::View input{shape, {1, row_stride, col_stride}, 2, Words(2 + rows * row_stride)};
        Words logical(planes * rows * cols);
        for (std::size_t p = 0; p < planes; ++p) {
            for (std::size_t r = 0; r < rows; ++r) {
                for (std::size_t c = 0; c < cols; ++c) {
                    input.storage[2 + p + r * row_stride + c * col_stride] =
                        logical[(p * rows + r) * cols + c] = static_cast<Word>(rng());
                }
            }
        }

        const ti::Shape shapes[] = {{{rows, cols}}, {{planes, cols}}, {{planes, rows}}};
        for (std::size_t axis = 0; axis < 3; ++axis) {
            const auto& output_shape = shapes[axis];
            std::vector<Words> groups(output_shape.extents[0] * output_shape.extents[1]);
            for (std::size_t p = 0; p < planes; ++p) {
                for (std::size_t r = 0; r < rows; ++r) {
                    for (std::size_t c = 0; c < cols; ++c) {
                        const auto group = axis == 0 ? r * cols + c :
                                           axis == 1 ? p * cols + c : p * rows + r;
                        groups[group].push_back(logical[(p * rows + r) * cols + c]);
                    }
                }
            }
            ti::Program program{{{"in", AC_U32, shape, AC_INPUT},
                                 {"sum", AC_U32, output_shape, AC_SUM, 0, 0, axis},
                                 {"min", AC_U32, output_shape, AC_MIN, 0, 0, axis},
                                 {"max", AC_U32, output_shape, AC_MAX, 0, 0, axis}}, {1, 2, 3}};
            Words sums, minima, maxima;
            for (const auto& group : groups) {
                std::uint64_t total = 0;
                for (auto value : group) total += value;
                sums.push_back(static_cast<Word>(total));
                const auto [low, high] = std::minmax_element(group.begin(), group.end());
                minima.push_back(*low);
                maxima.push_back(*high);
            }
            const auto out = ti::interpret(program, {{"in", input}});
            check(out.at("sum").shape == output_shape && out.at("sum").words == sums);
            check(out.at("min").shape == output_shape && out.at("min").words == minima);
            check(out.at("max").shape == output_shape && out.at("max").words == maxima);
        }
    }

    ti::Program program{{{"in", AC_U32, {{3}}, AC_INPUT},
                         {"sum", AC_U32, {}, AC_SUM, 0, 999, 0}}, {1}};
    const ti::Bindings inputs{{"in", {{{3}}, {0}, 0, {std::numeric_limits<Word>::max()}}}};
    check(ti::interpret(program, inputs).at("sum").words == Words{0xfffffffdu});
    program.nodes[1].axis = 1;
    rejects([&] { ti::interpret(program, inputs); });
    program.nodes[1].axis = 0;
    program.nodes[1].shape = {{1}}; // this reduction drops the axis
    rejects([&] { ti::interpret(program, inputs); });
    program.nodes[1].shape = {};
    program.nodes[1].op = AC_ADD;
    rejects([&] { ti::interpret(program, inputs); });
    program.nodes[1].op = AC_SUM;
    program.nodes[0].shape = {};
    rejects([&] { ti::interpret(program, {{"in", {{}, {}, 0, {7}}}}); });
}

void test_matrix_products(std::mt19937& rng) {
    for (std::size_t rows : {1u, 2u, 7u}) {
        for (std::size_t shared : {1u, 3u, 5u}) {
            for (std::size_t cols : {1u, 4u, 6u}) {
                const ti::Shape a_shape{{rows, shared}}, b_shape{{shared, cols}}, c_shape{{rows, cols}};
                ti::View a{a_shape, {shared + 2, 1}, 1, Words(1 + rows * (shared + 2))};
                ti::View b{b_shape, {1, shared + 1}, 2, Words(2 + cols * (shared + 1))};
                std::vector<Words> a_rows(rows, Words(shared));
                std::vector<Words> b_cols(cols, Words(shared));
                for (std::size_t row = 0; row < rows; ++row) {
                    for (std::size_t k = 0; k < shared; ++k)
                        a.storage[1 + row * (shared + 2) + k] =
                            a_rows[row][k] = static_cast<Word>(rng());
                }
                for (std::size_t col = 0; col < cols; ++col) {
                    for (std::size_t k = 0; k < shared; ++k)
                        b.storage[2 + col * (shared + 1) + k] =
                            b_cols[col][k] = static_cast<Word>(rng());
                }
                ti::Program program{{{"a", AC_U32, a_shape, AC_INPUT},
                                     {"b", AC_U32, b_shape, AC_INPUT},
                                     {"c", AC_U32, c_shape, AC_MUL, 0, 1, {}, ti::Product::matrix},
                                     {"sum", AC_U32, {{cols}}, AC_SUM, 2, 0, 0}}, {2, 3}};
                Words expected;
                std::vector<std::uint64_t> column_sums(cols);
                constexpr auto mask = std::numeric_limits<Word>::max();
                for (const auto& row : a_rows) {
                    for (std::size_t col = 0; col < cols; ++col) {
                        std::uint64_t dot = 0;
                        for (std::size_t k = 0; k < shared; ++k)
                            dot += (std::uint64_t{row[k]} * b_cols[col][k]) & mask;
                        expected.push_back(static_cast<Word>(dot & mask));
                        column_sums[col] += dot & mask;
                    }
                }
                const auto out = ti::interpret(program, {{"a", a}, {"b", b}});
                check(out.at("c").shape == c_shape && out.at("c").words == expected);
                check(out.at("sum").words == Words(column_sums.begin(), column_sums.end()));
            }
        }
    }

    ti::Program program{{{"a", AC_U32, {{1, 3}}, AC_INPUT}, {"b", AC_U32, {{3, 1}}, AC_INPUT},
                         {"c", AC_U32, {{1, 1}}, AC_MUL, 0, 1, {}, ti::Product::matrix}}, {2}};
    const auto max_word = std::numeric_limits<Word>::max();
    ti::Bindings inputs{{"a", {{{1, 3}}, {0, 0}, 0, {max_word}}},
                        {"b", {{{3, 1}}, {0, 0}, 0, {max_word}}}};
    check(ti::interpret(program, inputs).at("c").words == Words{3});
    program.nodes[2].shape = {{1}};
    rejects([&] { ti::interpret(program, inputs); });
    program.nodes[2].shape = {{1, 1}};
    program.nodes[2].op = AC_ADD;
    rejects([&] { ti::interpret(program, inputs); });
    program.nodes[2].op = AC_MUL;
    program.nodes[2].right = 2;
    rejects([&] { ti::interpret(program, inputs); });
    program.nodes[2].right = 1;
    program.nodes[1].shape = inputs["b"].shape = {{3}};
    inputs["b"].strides = {0};
    rejects([&] { ti::interpret(program, inputs); });
    program.nodes[1].shape = inputs["b"].shape = {{2, 1}};
    inputs["b"].strides = {0, 0};
    rejects([&] { ti::interpret(program, inputs); });

    // Both inputs and the result fit the element limit, but the dot-product work does not.
    program.nodes[0].shape = inputs["a"].shape = {{257, 256}};
    program.nodes[1].shape = inputs["b"].shape = {{256, 1024}};
    program.nodes[2].shape = {{257, 1024}}; // 257 * 256 * 1024 > 2^26
    rejects([&] { ti::interpret(program, inputs); });
}

void test_scan_and_engine() {
    const ti::Shape matrix{{2, 3}};
    ti::Bindings inputs{{"a", {matrix, {1, 2}, 0, {0xffffffffu, 3, 2, 4, 9, 5}}}};
    ti::Program scan{{{"a", AC_U32, matrix, AC_INPUT},
                      {"s", AC_U32, matrix, AC_SUM, 0, 0, 1, ti::Product::elementwise,
                       ti::AxisMode::inclusive_scan}}, {1}};
    check(ti::interpret(scan, inputs).at("s").words == Words{0xffffffffu, 1, 10, 3, 7, 12});
    scan.nodes[1].axis = 0;
    scan.nodes[1].op = AC_MIN;
    check(ti::interpret(scan, inputs).at("s").words == Words{0xffffffffu, 2, 9, 3, 2, 5});
    rejects([&] { ti::interpret(scan, inputs, ti::Limits{11 * sizeof(Word), 12}); });
    rejects([&] { ti::interpret(scan, inputs, ti::Limits{12 * sizeof(Word), 11}); });

    Engine engine;
    engine.add(simd_cpu());
    rejects([&] { ti::execute_vector(engine, scan, inputs); });
    ti::Program flat{{{"a", AC_U32, matrix, AC_INPUT}, {"b", AC_U32, matrix, AC_INPUT},
                      {"c", AC_U32, matrix, AC_MUL, 0, 1}, {"s", AC_U32, {}, AC_SUM, 2}}, {2, 3}};
    inputs.emplace("b", ti::View{matrix, {0, 0}, 0, {7}});
    auto options = Options{};
    options.tile_words = 2;
    options.only_resource = "cpu.simd";
    const auto reference = ti::interpret(flat, inputs, ti::Limits{18 * sizeof(Word), 24});
    const auto lowered = ti::execute_vector(engine, flat, inputs, options, ti::Limits{30 * sizeof(Word), 24});
    check(lowered.at("s").words == reference.at("s").words);
    check(lowered.at("c").words == reference.at("c").words && lowered.at("c").shape == matrix);
    rejects([&] { ti::execute_vector(engine, flat, inputs, options, ti::Limits{29 * sizeof(Word), 24}); });
    rejects([&] { ti::interpret(flat, inputs, ti::Limits{18 * sizeof(Word), 23}); });

    ti::Program chain{{{"a", AC_U32, matrix, AC_INPUT}, {"b", AC_U32, matrix, AC_ADD, 0, 0},
                       {"c", AC_U32, matrix, AC_ADD, 1, 1}, {"d", AC_U32, matrix, AC_ADD, 2, 2}}, {3}};
    inputs.erase("b");
    const auto output = ti::interpret(chain, inputs, ti::Limits{12 * sizeof(Word), 24});
    check(output.at("d").words == Words{0xfffffff8u, 16, 72, 24, 32, 40});
    chain.outputs.push_back(3);
    rejects([&] { ti::interpret(chain, inputs); });
}

int main() {
    std::mt19937 rng(8162);
    auto scalar = scalar_cpu();
    auto simd = simd_cpu();
    for (auto op : {AC_ADD, AC_SUB, AC_MUL, AC_AND, AC_OR, AC_XOR, AC_MIN, AC_MAX}) {
        for (std::size_t rows : {1u, 2u, 7u}) {
            for (std::size_t cols : {1u, 3u, 9u}) {
                ti::Shape shape{{rows, cols}};
                // a is padded row-major; b uses a transposed physical layout.
                ti::View a{shape, {cols + 2, 1}, 1, Words(rows * (cols + 2) + 1)};
                ti::View b{shape, {1, rows}, 0, Words(rows * cols)};
                for (auto& x : a.storage) x = rng();
                for (auto& x : b.storage) x = rng();
                auto av = a.materialize(), bv = b.materialize();
                ti::Program p{{{"a", AC_U32, shape, AC_INPUT},
                               {"b", AC_U32, shape, AC_INPUT},
                               {"c", AC_U32, shape, op, 0, 1},
                               {"s", AC_U32, {}, AC_SUM, 2}}, {2, 3}};
                auto out = ti::interpret(p, {{"a", a}, {"b", b}});
                Words expected(av.size()), vectorized(av.size());
                scalar.execute(AC_U32, op, av, bv, expected);
                simd.execute(AC_U32, op, av, bv, vectorized);
                check(out.at("c").words == expected && expected == vectorized);
                Word sum = 0;
                for (auto x : expected) sum += x;
                check(out.at("s").words == Words{sum});
                Word provider_sum = 0;
                simd.execute(AC_U32, AC_SUM, expected, {}, std::span<Word>(&provider_sum, 1));
                check(sum == provider_sum);
            }
        }
    }
    ti::View broadcast{{{2, 3}}, {0, 0}, 0, {42}};
    check(broadcast.materialize() == Words(6, 42));
    check(ti::View{{}, {}, 0, {7}}.materialize() == Words{7});
    rejects([] { ti::Shape{{0}}.elements(); });
    rejects([] { ti::Shape{{ti::max_elements, 2}}.elements(); });
    rejects([] { ti::Shape{std::vector<std::size_t>(9, 1)}.elements(); });
    rejects([] { ti::View{{{2}}, {1}, 0, {1}}.materialize(); });
    rejects([] { ti::View{{{2, 2}}, {std::numeric_limits<std::size_t>::max(), 1}, 0, {1}}.materialize(); });
    ti::Program p{{{"a", AC_U32, {{2}}, AC_INPUT},
                   {"b", AC_U32, {{1, 2}}, AC_INPUT},
                   {"c", AC_U32, {{2}}, AC_ADD, 0, 1}}, {2}};
    ti::Bindings inputs{{"a", {{{2}}, {1}, 0, {1, 2}}},
                        {"b", {{{1, 2}}, {2, 1}, 0, {1, 2}}}};
    rejects([&] { ti::interpret(p, inputs); });
    p.nodes[2].op = AC_SUM;
    rejects([&] { ti::interpret(p, inputs); }); // rank-one is not scalar
    p.nodes[2].shape = {};
    check(ti::interpret(p, inputs).at("c").words == Words{3});
    p.nodes[2].type = AC_F32;
    rejects([&] { ti::interpret(p, inputs); });
    test_axis_reductions(rng);
    test_matrix_products(rng);
    test_scan_and_engine();
    std::cout << "tensor reference differential tests passed\n";
}
