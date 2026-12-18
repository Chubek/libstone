#include "internal.hpp"
#include <bit>
namespace pask {
double Value::real() const {
    if (data.index() == 1)
        return integer().get_d();
    if (data.index() == 2)
        return get<mpq_class>(data).get_d();
    if (data.index() == 3)
        return get<double>(data);
    fail("expected number, got " + show());
}
long Value::index() const {
    require(data.index() == 1 && integer().fits_slong_p() && integer() >= 0,
            "expected nonnegative machine index");
    return integer().get_si();
}
string kind(const Value &v) {
    static const string kinds[] = {"absent", "integer", "rational",    "f64",
                                   "bool",   "string",  "vector<any>", "any"};
    return kinds[v.data.index()];
}
string Value::show() const {
    switch (data.index()) {
    case 0:
        return "absent";
    case 1:
        return integer().get_str();
    case 2:
        return get<mpq_class>(data).get_str();
    case 3: {
        ostringstream o;
        o << setprecision(17) << real();
        return o.str();
    }
    case 4:
        return boolean() ? "true" : "false";
    case 5: {
        string s = "\"";
        for (char c : str()) {
            if (c == '"' || c == '\\')
                s += '\\';
            if (c == '\n')
                s += "\\n";
            else if (c == '\t')
                s += "\\t";
            else if (c == '\r')
                s += "\\r";
            else
                s += c;
        }
        return s + "\"";
    }
    case 6: {
        Ports p;
        for (auto &v : list())
            p.push_back(v.show());
        return "[" + join(p) + "]";
    }
    default: {
        Ports p;
        for (auto &[k, v] : fields())
            p.push_back(k + ":" + v.show());
        return "{" + join(p) + "}";
    }
    }
}
static mpq_class ratio(const Value &v) {
    if (v.data.index() == 1)
        return mpq_class(v.integer());
    if (v.data.index() == 2)
        return get<mpq_class>(v.data);
    require(isfinite(v.real()), "nonfinite rational");
    return mpq_class(v.real());
}
static int width(string t) {
    return fixedInt(t) ? (t.ends_with("size") ? int(sizeof(size_t) * 8) : stoi(t.substr(1))) : 64;
}
Value convert(Value v, string t, bool cast) {
    if (t.empty() || t == "any" || t.size() == 1 || v.absent())
        return v;
    if (floating(t))
        return Value(t == "f32" ? double(float(v.real())) : v.real(), v.tangent);
    if (t == "rational")
        return ratio(v);
    if (t == "integer" || t == "nat" || fixedInt(t)) {
        if (cast && v.data.index() != 1)
            v = mpz_class(ratio(v));
        auto &x = v.integer();
        if (t == "nat")
            require(x >= 0, "negative natural");
        if (fixedInt(t)) {
            bool sign = t[0] == 'i';
            mpz_class hi = mpz_class(1) << (width(t) - sign);
            mpz_class lo = 0;
            if (sign)
                lo = -hi;
            require(x >= lo && x < hi, "overflow for " + t + ": " + v.show());
        }
        return v;
    }
    if (sequence(t)) {
        Args a;
        for (auto &e : v.list())
            a.push_back(convert(e, e.array() && !sequence(element(t)) ? t : element(t), cast));
        return a;
    }
    if (t == "bool")
        v.boolean();
    else if (t == "string" || t == "bytes" || t == "char" ||
             (t.starts_with("graph") && v.data.index() != 7))
        v.str();
    return v;
}
Value binary(string op, Value a, Value b, string t) {
    if (a.array() || b.array()) {
        size_t n = a.array() ? a.list().size() : b.list().size();
        if (a.array() && b.array())
            require(n == b.list().size(), "shape mismatch");
        Args r;
        for (size_t i = 0; i < n; ++i)
            r.push_back(binary(op, a.array() ? a.list()[i] : a, b.array() ? b.list()[i] : b,
                               sequence(t) ? element(t) : t));
        return r;
    }
    if (oneof(op, "lt le gt ge eq ne cmp")) {
        int c;
        if (numeric(kind(a)) && numeric(kind(b))) {
            if (a.data.index() == 3 || b.data.index() == 3) {
                double x = a.real(), y = b.real();
                if (isnan(x) || isnan(y)) {
                    require(op != "cmp", "unordered");
                    return op == "ne";
                }
                c = (x > y) - (x < y);
            } else
                c = cmp(ratio(a), ratio(b));
        } else {
            require(a.data.index() == b.data.index(), "incompatible comparison");
            c = a.show().compare(b.show());
        }
        if (op == "cmp")
            return long((c > 0) - (c < 0));
        return op == "eq"   ? c == 0
               : op == "ne" ? c != 0
               : op == "lt" ? c < 0
               : op == "le" ? c <= 0
               : op == "gt" ? c > 0
                            : c >= 0;
    }
    if (oneof(op, "and or xor") && a.data.index() == 4)
        return op == "and"  ? a.boolean() && b.boolean()
               : op == "or" ? a.boolean() || b.boolean()
                            : a.boolean() != b.boolean();
    if (op == "min" || op == "max")
        return binary(op == "min" ? "le" : "ge", a, b).boolean() ? a : b;
    if (floating(t) || a.data.index() == 3 || b.data.index() == 3) {
        double x = a.real(), y = b.real(), u = a.tangent, v = b.tangent;
        if (op == "add")
            return Value(x + y, u + v);
        if (op == "sub")
            return Value(x - y, u - v);
        if (op == "mul")
            return Value(x * y, u * y + v * x);
        if (op == "div") {
            require(y != 0, "division by zero");
            return Value(x / y, (u * y - v * x) / (y * y));
        }
        if (op == "pow")
            return Value(pow(x, y),
                         (u ? u * y * pow(x, y - 1) : 0) + (v ? v * pow(x, y) * log(x) : 0));
        if (op == "rem" || op == "mod") {
            require(y != 0, "division by zero");
            return op == "rem" ? fmod(x, y) : x - y * floor(x / y);
        }
        fail("invalid float op " + op);
    }
    if (t == "rational" || a.data.index() == 2 || b.data.index() == 2) {
        mpq_class x = ratio(a), y = ratio(b), r;
        if (op == "add")
            r = x + y;
        else if (op == "sub")
            r = x - y;
        else if (op == "mul")
            r = x * y;
        else if (op == "div") {
            require(y != 0, "division by zero");
            r = x / y;
        } else
            fail("invalid rational op");
        return r;
    }
    mpz_class x = a.integer(), y = b.integer(), r;
    if (op == "add")
        r = x + y;
    else if (op == "sub")
        r = x - y;
    else if (op == "mul")
        r = x * y;
    else if (oneof(op, "div rem mod")) {
        require(y != 0, "division by zero");
        if (op == "div")
            r = x / y;
        else if (op == "rem")
            r = x % y;
        else
            mpz_fdiv_r(r.get_mpz_t(), x.get_mpz_t(), y.get_mpz_t());
    } else if (op == "pow") {
        auto k = b.index();
        require(k <= 1000000, "power limit");
        mpz_pow_ui(r.get_mpz_t(), x.get_mpz_t(), k);
    } else if (op == "and")
        r = x & y;
    else if (op == "or")
        r = x | y;
    else if (op == "xor")
        r = x ^ y;
    else if (oneof(op, "rotl rotr shl lshr ashr")) {
        int w = width(t);
        long k = b.index();
        require(k < w, "shift out of range");
        mpz_class mod = mpz_class(1) << w, mask = mod - 1;
        if (op == "ashr")
            r = x >> k;
        else if (op == "shl")
            r = x << k;
        else if (op == "lshr")
            r = (x & mask) >> k;
        else {
            x &= mask;
            if (op == "rotr")
                k = w - k;
            r = ((x << k) | (x >> (w - k))) & mask;
            if (t.starts_with("i") && r >= mod / 2)
                r -= mod;
        }
    } else
        fail("invalid integer operation " + op);
    return convert(r, t);
}
Value unary(string op, Value a, string t) {
    if (a.array()) {
        Args r;
        for (auto &e : a.list())
            r.push_back(unary(op, e, sequence(t) ? element(t) : t));
        return r;
    }
    if (op == "neg")
        return binary("sub", 0L, a, t);
    if (op == "abs")
        return binary("lt", a, 0L).boolean() ? unary("neg", a, t) : a;
    if (op == "relu")
        return binary("gt", a, 0L).boolean() ? a : Value(0.0);
    if (op == "not" && a.data.index() == 4)
        return !a.boolean();
    if (oneof(op, "not popcnt bitrev bswap ctz clz")) {
        int w = width(t);
        mpz_class m = mpz_class(1) << w, x = a.integer() & (m - 1), r = 0;
        if (op == "not" && t.empty())
            return mpz_class(~a.integer());
        if (op == "not")
            r = (~x) & (m - 1);
        else if (op == "popcnt")
            return long(mpz_popcount(x.get_mpz_t()));
        else if (op == "clz")
            return long(x == 0 ? w : w - mpz_sizeinbase(x.get_mpz_t(), 2));
        else if (op == "ctz")
            return long(x == 0 ? w : mpz_scan1(x.get_mpz_t(), 0));
        else
            for (int i = 0; i < w; i++)
                if (mpz_tstbit(x.get_mpz_t(), i))
                    mpz_setbit(r.get_mpz_t(),
                               op == "bitrev" ? w - 1 - i : w - 8 - (i / 8) * 8 + i % 8);
        if (t.starts_with("i") && r >= m / 2)
            r -= m;
        return r;
    }
    double x = a.real(), d = a.tangent;
    if (op == "sqrt") {
        require(x >= 0, "sqrt domain");
        return Value(sqrt(x), d ? d / (2 * sqrt(x)) : 0);
    }
    if (op == "sin")
        return Value(sin(x), d * cos(x));
    if (op == "cos")
        return Value(cos(x), -d * sin(x));
    if (op == "exp")
        return Value(exp(x), d * exp(x));
    if (op == "log") {
        require(x > 0, "log domain");
        return Value(log(x), d / x);
    }
    if (op == "tanh") {
        double y = tanh(x);
        return Value(y, d * (1 - y * y));
    }
    if (op == "sigmoid") {
        double y = 1 / (1 + exp(-x));
        return Value(y, d * y * (1 - y));
    }
    if (op == "isnan")
        return isnan(x);
    if (op == "isinf")
        return isinf(x);
    fail("unknown unary " + op);
}
static Value dot(const Args &a, const Args &b) {
    require(a.size() == b.size(), "dot size mismatch");
    Value v = 0L;
    for (size_t i = 0; i < a.size(); i++)
        v = binary("add", v, binary("mul", a[i], b[i]));
    return v;
}
static Args transpose(const Args &a) {
    require(!a.empty(), "empty matrix");
    size_t n = a.front().list().size();
    for (auto &v : a)
        require(v.list().size() == n, "ragged matrix");
    Args r;
    for (size_t j = 0; j < n; ++j) {
        Args col;
        for (auto &row : a)
            col.push_back(row.list()[j]);
        r.emplace_back(col);
    }
    return r;
}
static void flatten(const Value &v, Args &r) {
    if (v.array())
        for (auto &e : v.list())
            flatten(e, r);
    else
        r.push_back(v);
}
static Value reshape(const Args &a, const Args &dims, size_t d, size_t &i) {
    if (d == dims.size())
        return a.at(i++);
    long n = dims[d].index();
    require(n <= 1000000, "shape limit");
    Args r;
    for (long j = 0; j < n; ++j)
        r.push_back(reshape(a, dims, d + 1, i));
    return r;
}
Results primitive(const Node &n, const Args &a) {
    auto op = n.op, t = n.type;
    auto out = [&](Value v) -> Results { return {{"value", convert(v, t)}}; };
    if (op == "const")
        return out(Value::parse(n.attr("value")));
    if (op == "trap")
        fail(n.attr("message", "trap"));
    auto &x = a.at(0);
    if (oneof(op, "einsum contract gemm gemv conv pool scatter"))
        return out(tensorOp(n, a));
    if (op == "identity" || op == "freeze" || op == "thaw")
        return out(x);
    if (op == "cast")
        return out(convert(x, t, true));
    if (op == "bitcast") {
        if (t == "u64")
            return out(mpz_class((unsigned long)bit_cast<uint64_t>(x.real())));
        if (t == "f64")
            return out(bit_cast<double>(uint64_t(convert(x, "u64").integer().get_ui())));
        if (t == "u32")
            return out(mpz_class((unsigned long)bit_cast<uint32_t>(float(x.real()))));
        if (t == "f32")
            return out(double(bit_cast<float>(uint32_t(convert(x, "u32").integer().get_ui()))));
        fail("unsupported bitcast");
    }
    if (op == "assert") {
        require(x.boolean(), n.attr("message", "assertion failed"));
        return out(x);
    }
    if (op == "discard")
        return out(true);
    if (op == "select")
        return out(a[x.boolean() ? 1 : 2]);
    if (op == "switch")
        return {{"true", x.boolean() ? a[1] : Value{}}, {"false", x.boolean() ? Value{} : a[1]}};
    if (op == "guard")
        return out(x.boolean() ? a[1] : Value{});
    if (op == "divmod")
        return {{"quotient", binary("div", x, a[1], t)}, {"remainder", binary("rem", x, a[1], t)}};
    if (op == "fma") {
        auto v = binary("add", binary("mul", x, a[1]), a[2]);
        if (v.data.index() == 3)
            v.data = fma(x.real(), a[1].real(), a[2].real());
        return out(v);
    }
    if (op == "length")
        return out(long(x.array() ? x.list().size() : x.str().size()));
    if (op == "slice") {
        auto i = x.list().begin();
        size_t k = a[1].index(), m = a[2].index();
        require(k <= x.list().size() && m <= x.list().size() - k, "slice bounds");
        return out(Args(i + k, i + k + m));
    }
    if (op == "concat") {
        Args r = x.list();
        auto &b = a[1].list();
        r.insert(r.end(), b.begin(), b.end());
        return out(r);
    }
    if (op == "gather") {
        Args r;
        for (auto &i : a[1].list())
            r.push_back(x.list().at(i.index()));
        return out(r);
    }
    if (op == "dot")
        return out(dot(x.list(), a[1].list()));
    if (op == "outer" || op == "broadcast_add") {
        Args r;
        for (auto &e : x.list())
            r.push_back(binary(op == "outer" ? "mul" : "add", e, a[1]));
        return out(r);
    }
    if (op == "transpose")
        return out(transpose(x.list()));
    if (op == "matmul") {
        auto b = transpose(a[1].list());
        Args r;
        for (auto &row : x.list()) {
            Args items;
            for (auto &col : b)
                items.push_back(dot(row.list(), col.list()));
            r.emplace_back(items);
        }
        return out(r);
    }
    if (op == "flatten" || op == "reshape" || op == "norm" || op == "sum") {
        Args flat;
        flatten(x, flat);
        if (op == "flatten")
            return out(flat);
        if (op == "norm")
            return out(unary("sqrt", dot(flat, flat)));
        if (op == "sum") {
            Value v = 0L;
            for (auto &item : flat)
                v = binary("add", v, item);
            return out(v);
        }
        size_t i = 0;
        auto dims = Value::parse(n.attr("shape"));
        auto r = reshape(flat, dims.list(), 0, i);
        require(i == flat.size(), "reshape size");
        return out(r);
    }
    if (op == "softmax") {
        auto &v = x.list();
        require(!v.empty(), "empty softmax");
        double m = v[0].real();
        for (auto &e : v)
            m = max(m, e.real());
        auto e = unary("exp", binary("sub", x, m));
        Value total = 0L;
        for (auto &f : e.list())
            total = binary("add", total, f);
        return out(binary("div", e, total));
    }
    if (oneof(op, "eq ne lt le gt ge cmp"))
        return {{"value", binary(op, x, a[1])}};
    if (oneof(op, "isnan isinf"))
        return {{"value", unary(op, x)}};
    if (a.size() == 1)
        return out(unary(op, x, t));
    return out(binary(op, x, a[1], t));
}
} // namespace pask
