#include "internal.hpp"
#include <span>
#include <string_view>
namespace pask {
namespace {
using Shape = vector<size_t>;
Shape shape(const Value &v) {
    if (!v.array()) {
        require(numeric(kind(v)), "expected numeric tensor elements");
        return {};
    }
    const auto &items = v.list();
    Shape r{items.size()};
    if (!items.empty()) {
        auto inner = shape(items.front());
        for (size_t i = 1; i < items.size(); ++i)
            require(shape(items[i]) == inner, "ragged tensor");
        r.insert(r.end(), inner.begin(), inner.end());
    }
    return r;
}
template <class F> Value generate(const Shape &s, size_t i, Shape &idx, F &f) {
    if (i == s.size())
        return f(idx);
    Args r;
    for (size_t j = 0; j < s[i]; j++) {
        idx.push_back(j);
        r.push_back(generate(s, i + 1, idx, f));
        idx.pop_back();
    }
    return r;
}
Value einsum(span<const Value> a, string expr) {
    erase_if(expr, [](char c) { return string_view(" \t\n\r\f\v").find(c) != string_view::npos; });
    auto arrow = expr.find("->");
    require(arrow != string::npos, "einsum needs explicit output");
    string_view output = string_view(expr).substr(arrow + 2);
    string_view inputs = string_view(expr).substr(0, arrow);
    vector<string_view> labels;
    map<char, size_t> extent;
    for (size_t i = 0; i < a.size(); ++i) {
        auto comma = inputs.find(',');
        require((comma != string_view::npos) == (i + 1 < a.size()), "einsum operand count");
        auto l = inputs.substr(0, comma);
        labels.push_back(l);
        if (comma != string_view::npos)
            inputs.remove_prefix(comma + 1);
        auto dims = shape(a[i]);
        // Nested arrays encode no extents beyond the first zero-length axis.
        bool endsWithZero = !dims.empty() && dims.back() == 0;
        require(l.size() >= dims.size() && (endsWithZero || l.size() == dims.size()),
                "einsum rank");
        for (size_t j = 0; j < l.size(); j++) {
            char c = l[j];
            require((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'), "invalid einsum label");
            if (j < dims.size()) {
                auto [it, fresh] = extent.emplace(c, dims[j]);
                require(fresh || it->second == dims[j], "einsum extent mismatch");
            }
        }
    }
    for (auto operand : labels)
        for (char c : operand)
            require(extent.count(c), string("cannot infer einsum extent for ") + c);
    string order;
    set<char> used;
    Shape dims;
    for (char c : output) {
        require(extent.count(c) && used.insert(c).second, "invalid output labels");
        dims.push_back(extent[c]);
    }
    for (auto &[c, size] : extent)
        if (!used.count(c))
            order += c;
    map<char, size_t> index;
    function<Value(size_t)> reduce = [&](size_t k) -> Value {
        if (k == order.size()) {
            Value r;
            for (size_t i = 0; i < a.size(); i++) {
                auto *v = &a[i];
                for (char c : labels[i])
                    v = &v->list().at(index[c]);
                r = i == 0 ? *v : binary("mul", r, *v);
            }
            return r;
        }
        Value sum = 0L;
        char c = order[k];
        for (size_t j = 0; j < extent[c]; j++) {
            index[c] = j;
            sum = binary("add", sum, reduce(k + 1));
        }
        return sum;
    };
    Shape idx;
    auto item = [&](const Shape &is) {
        for (size_t j = 0; j < is.size(); j++)
            index[output[j]] = is[j];
        return reduce(0);
    };
    return generate(dims, 0, idx, item);
}
} // namespace
Value tensorOp(const Node &n, const Args &a) {
    auto op = n.op;
    if (op == "einsum" || op == "contract")
        return einsum(a, n.attr("expr", "ij,jk->ik"));
    if (op == "matmul")
        return einsum(a, "ik,kj->ij");
    if (op == "gemv")
        return einsum(a, "ij,j->i");
    if (op == "gemm") {
        auto product = einsum(span(a).first(2), "ik,kj->ij");
        require(!a[2].array() || shape(a[2]) == shape(product), "gemm accumulator shape mismatch");
        return binary("add", binary("mul", Value::parse(n.attr("alpha", "1")), product),
                      binary("mul", Value::parse(n.attr("beta", "1")), a[2]));
    }
    if (op == "scatter") {
        auto r = a[0].list();
        auto &idx = a[1].list();
        auto &v = a[2].list();
        require(idx.size() == v.size(), "scatter length mismatch");
        for (size_t i = 0; i < idx.size(); i++)
            r.at(idx[i].index()) = v[i];
        return r;
    }
    auto x = shape(a[0]);
    require(x.size() == 2, "expected matrix");
    size_t stride = Value::parse(n.attr("stride", "1")).index(),
           w = Value::parse(n.attr("window", "2")).index();
    auto kernel = op == "pool" ? Shape{w, w} : shape(a[1]);
    require(stride && kernel.size() == 2 && kernel[0] && kernel[1] && x[0] >= kernel[0] &&
                x[1] >= kernel[1],
            "bad window");
    Shape dims{1 + (x[0] - kernel[0]) / stride, 1 + (x[1] - kernel[1]) / stride}, idx;
    auto item = [&](const Shape &is) {
        Value r;
        bool maximum = op == "pool" && n.attr("mode", "max") == "max";
        for (size_t i = 0; i < kernel[0]; i++)
            for (size_t j = 0; j < kernel[1]; j++) {
                auto v = a[0].list()[is[0] * stride + i].list()[is[1] * stride + j];
                if (op == "conv")
                    v = binary("mul", v, a[1].list()[i].list()[j]);
                r = r.absent() ? v : binary(maximum ? "max" : "add", r, v);
            }
        if (op == "pool" && !maximum)
            r = binary("div", r, double(kernel[0] * kernel[1]));
        return r;
    };
    return generate(dims, 0, idx, item);
}
} // namespace pask
