#include "viz/smt.hpp"

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wshadow"
#pragma clang diagnostic ignored "-Wconversion"
#pragma clang diagnostic ignored "-Wsign-conversion"
#pragma clang diagnostic ignored "-Wpedantic"
#endif
#include "z3++.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

#include <cctype>
#include <iomanip>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace viz::smt {

namespace {

struct ContextHolder {
    z3::context ctx;
};

bool sorts_compatible_for_eq(const z3::expr& x, const z3::expr& y) {
    const z3::sort sx = x.get_sort();
    const z3::sort sy = y.get_sort();
    if (Z3_is_eq_sort(x.ctx(), sx, sy)) {
        return true;
    }
    return (sx.is_int() && sy.is_real()) || (sx.is_real() && sy.is_int());
}

z3::expr real_const_for(z3::context& ctx, double v) {
    std::ostringstream oss;
    oss << std::setprecision(17) << v;
    return ctx.real_val(oss.str().c_str());
}

std::string to_lower_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char ch : sv) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

std::string trim_sv(std::string_view sv) {
    std::size_t b = 0;
    while (b < sv.size() && std::isspace(static_cast<unsigned char>(sv[b]))) {
        ++b;
    }
    std::size_t e = sv.size();
    while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) {
        --e;
    }
    return std::string(sv.substr(b, e - b));
}

bool is_ident_start(char c) {
    const auto u = static_cast<unsigned char>(c);
    return std::isalpha(u) || c == '_';
}

bool is_ident_char(char c) {
    const auto u = static_cast<unsigned char>(c);
    return std::isalnum(u) || c == '_';
}

bool is_valid_ident(const std::string& s) {
    if (s.empty() || !is_ident_start(s[0])) {
        return false;
    }
    for (std::size_t i = 1; i < s.size(); ++i) {
        if (!is_ident_char(s[i])) {
            return false;
        }
    }
    return true;
}

struct ParsedSort {
    bool valid = false;
    Sort sort = Sort::Int;
    unsigned bv_bits = 0;
};

ParsedSort parse_sort_name(std::string_view sv) {
    std::string s = to_lower_ascii(trim_sv(sv));
    // Strip trailing period if present
    while (!s.empty() && s.back() == '.') {
        s.pop_back();
    }
    s = trim_sv(s);

    if (s == "int" || s == "integer" || s == "integers" || s == "z") {
        return {true, Sort::Int, 0};
    }
    if (s == "real" || s == "reals" || s == "r" || s == "float" || s == "double") {
        return {true, Sort::Real, 0};
    }
    if (s == "bool" || s == "boolean" || s == "booleans") {
        return {true, Sort::Bool, 0};
    }

    auto parse_bv_digits = [](const std::string& digits) -> ParsedSort {
        if (digits.empty()) {
            return {};
        }
        for (char c : digits) {
            if (!std::isdigit(static_cast<unsigned char>(c))) {
                return {};
            }
        }
        const unsigned long bits = std::stoul(digits);
        if (bits == 0 || bits > 1024) {
            return {};
        }
        return {true, Sort::Int, static_cast<unsigned>(bits)};
    };

    if (s.rfind("bv(", 0) == 0 && s.back() == ')') {
        return parse_bv_digits(trim_sv(std::string_view(s).substr(3, s.size() - 4)));
    }
    if (s.rfind("bitvec(", 0) == 0 && s.back() == ')') {
        return parse_bv_digits(trim_sv(std::string_view(s).substr(7, s.size() - 8)));
    }
    if (s.size() > 2 && s.rfind("bv", 0) == 0 && std::isdigit(static_cast<unsigned char>(s[2]))) {
        return parse_bv_digits(s.substr(2));
    }
    return {};
}

// Normalizes whitespace to single spaces and returns lowercased version alongside raw normalized text.
std::string collapse_spaces(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    bool prev_space = true;
    for (char ch : sv) {
        if (std::isspace(static_cast<unsigned char>(ch))) {
            if (!prev_space) {
                out.push_back(' ');
                prev_space = true;
            }
        } else {
            out.push_back(ch);
            prev_space = false;
        }
    }
    if (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

std::vector<std::string> split_statements(std::string_view text) {
    std::vector<std::string> out;
    std::string cur;
    int paren_depth = 0;

    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];

        // Line comments: # ... or // ...
        if (c == '#' || (c == '/' && i + 1 < text.size() && text[i + 1] == '/')) {
            while (i < text.size() && text[i] != '\n') {
                ++i;
            }
            if (paren_depth == 0) {
                std::string t = trim_sv(cur);
                if (!t.empty()) {
                    out.push_back(std::move(t));
                }
                cur.clear();
            } else {
                cur.push_back(' ');
            }
            continue;
        }

        if (c == '(') {
            ++paren_depth;
            cur.push_back(c);
        } else if (c == ')') {
            if (paren_depth > 0) {
                --paren_depth;
            }
            cur.push_back(c);
        } else if (c == ';' || (c == '\n' && paren_depth == 0)) {
            std::string t = trim_sv(cur);
            if (!t.empty()) {
                out.push_back(std::move(t));
            }
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }

    std::string t = trim_sv(cur);
    if (!t.empty()) {
        out.push_back(std::move(t));
    }
    return out;
}

// Rewrites controlled-English comparison phrases outside identifiers/numbers into symbols.
std::string rewrite_english_comparators(const std::string& stmt) {
    struct Repl {
        const char* phrase;
        const char* sym;
    };
    static constexpr Repl kRepls[] = {
        {"is greater than or equal to", " >= "},
        {"greater than or equal to", " >= "},
        {"is less than or equal to", " <= "},
        {"less than or equal to", " <= "},
        {"is not equal to", " != "},
        {"not equal to", " != "},
        {"is equal to", " == "},
        {"is greater than", " > "},
        {"greater than", " > "},
        {"is less than", " < "},
        {"less than", " < "},
        {"is at least", " >= "},
        {"is at most", " <= "},
        {"equals", " == "},
    };

    const std::string lower = to_lower_ascii(stmt);
    std::string out;
    out.reserve(stmt.size() + 16);

    std::size_t i = 0;
    while (i < stmt.size()) {
        const bool at_boundary = (i == 0) || !is_ident_char(stmt[i - 1]);
        bool matched = false;
        if (at_boundary) {
            for (const Repl& r : kRepls) {
                const std::size_t plen = std::char_traits<char>::length(r.phrase);
                if (i + plen <= lower.size() && lower.compare(i, plen, r.phrase) == 0) {
                    const bool end_boundary = (i + plen == lower.size()) || !is_ident_char(lower[i + plen]);
                    if (end_boundary) {
                        out += r.sym;
                        i += plen;
                        matched = true;
                        break;
                    }
                }
            }
        }
        if (!matched) {
            out.push_back(stmt[i]);
            ++i;
        }
    }
    return out;
}

bool split_top_level_keyword(const std::string& norm, const std::string& kw_lower, std::string& out_left, std::string& out_right) {
    const std::string lower = to_lower_ascii(norm);
    int depth = 0;
    for (std::size_t i = 0; i < lower.size(); ++i) {
        if (lower[i] == '(') {
            ++depth;
        } else if (lower[i] == ')') {
            if (depth > 0) {
                --depth;
            }
        } else if (depth == 0) {
            const bool start_ok = (i == 0) || !is_ident_char(lower[i - 1]);
            if (start_ok && i + kw_lower.size() <= lower.size() && lower.compare(i, kw_lower.size(), kw_lower) == 0) {
                const std::size_t end_i = i + kw_lower.size();
                const bool end_ok = (end_i == lower.size()) || !is_ident_char(lower[end_i]);
                if (end_ok) {
                    out_left = trim_sv(std::string_view(norm).substr(0, i));
                    out_right = trim_sv(std::string_view(norm).substr(end_i));
                    return true;
                }
            }
        }
    }
    return false;
}

std::vector<std::string> split_top_level_items(const std::string& s) {
    std::vector<std::string> items;
    if (s.find(',') != std::string::npos) {
        int depth = 0;
        std::size_t start = 0;
        for (std::size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '(') {
                ++depth;
            } else if (s[i] == ')') {
                if (depth > 0) {
                    --depth;
                }
            } else if (s[i] == ',' && depth == 0) {
                std::string tok = trim_sv(std::string_view(s).substr(start, i - start));
                if (!tok.empty()) {
                    items.push_back(std::move(tok));
                }
                start = i + 1;
            }
        }
        std::string tail = trim_sv(std::string_view(s).substr(start));
        if (!tail.empty()) {
            items.push_back(std::move(tail));
        }
    } else {
        std::istringstream iss(s);
        std::string tok;
        while (iss >> tok) {
            if (to_lower_ascii(tok) == "and") {
                continue;
            }
            items.push_back(std::move(tok));
        }
    }
    return items;
}

} // namespace

struct Expr::Impl {
    std::shared_ptr<ContextHolder> holder;
    std::optional<z3::expr> expr;
    std::string error;

    Impl(std::shared_ptr<ContextHolder> h, z3::expr e) : holder(std::move(h)), expr(std::move(e)) {}

    Impl(std::shared_ptr<ContextHolder> h, std::string err) : holder(std::move(h)), error(std::move(err)) {}

    static Expr make(std::shared_ptr<ContextHolder> h, z3::expr e) {
        return Expr(std::make_shared<Impl>(std::move(h), std::move(e)));
    }

    static Expr make_error(std::shared_ptr<ContextHolder> h, std::string err) {
        return Expr(std::make_shared<Impl>(std::move(h), std::move(err)));
    }

    static const std::shared_ptr<ContextHolder>& ctx_holder(const Expr& e) {
        return e.m_impl->holder;
    }

    template <typename Fn>
    static Expr eval_unary(const Expr& a, Fn&& fn) {
        if (!a.m_impl->error.empty()) {
            return make_error(a.m_impl->holder, a.m_impl->error);
        }
        if (!a.m_impl->expr.has_value() || !a.m_impl->holder) {
            return make_error(a.m_impl->holder, "Empty SMT expression");
        }
        try {
            return make(a.m_impl->holder, fn(*a.m_impl->expr));
        } catch (const z3::exception& e) {
            return make_error(a.m_impl->holder, e.msg());
        }
    }

    template <typename Fn>
    static Expr eval_binary(const Expr& a, const Expr& b, Fn&& fn) {
        if (!a.m_impl->error.empty()) {
            return make_error(a.m_impl->holder, a.m_impl->error);
        }
        if (!b.m_impl->error.empty()) {
            return make_error(b.m_impl->holder, b.m_impl->error);
        }
        if (!a.m_impl->expr.has_value() || !b.m_impl->expr.has_value() || !a.m_impl->holder || !b.m_impl->holder) {
            return make_error(a.m_impl->holder ? a.m_impl->holder : b.m_impl->holder, "Empty SMT expression");
        }
        if (a.m_impl->holder.get() != b.m_impl->holder.get()) {
            return make_error(a.m_impl->holder, "Expressions belong to different Solver instances");
        }
        try {
            return make(a.m_impl->holder, fn(*a.m_impl->expr, *b.m_impl->expr));
        } catch (const z3::exception& e) {
            return make_error(a.m_impl->holder, e.msg());
        }
    }

    template <typename Fn>
    static Expr eval_vec(const std::vector<Expr>& exprs, const char* fn_name, Fn&& fn) {
        if (exprs.empty()) {
            return make_error(nullptr, std::string(fn_name) + ": empty expression list");
        }
        const auto& h = exprs.front().m_impl->holder;
        if (!exprs.front().m_impl->error.empty()) {
            return make_error(h, exprs.front().m_impl->error);
        }
        if (!exprs.front().m_impl->expr.has_value() || !h) {
            return make_error(h, "Empty SMT expression");
        }
        z3::expr_vector vec(h->ctx);
        for (const Expr& e : exprs) {
            if (!e.m_impl->error.empty()) {
                return make_error(h, e.m_impl->error);
            }
            if (!e.m_impl->expr.has_value() || !e.m_impl->holder) {
                return make_error(h, "Empty SMT expression");
            }
            if (e.m_impl->holder.get() != h.get()) {
                return make_error(h, "Expressions belong to different Solver instances");
            }
            vec.push_back(*e.m_impl->expr);
        }
        try {
            return make(h, fn(vec));
        } catch (const z3::exception& e) {
            return make_error(h, e.msg());
        }
    }
};

Expr::Expr(std::shared_ptr<Impl> impl) : m_impl(std::move(impl)) {}

Expr operator-(const Expr& a) {
    return Expr::Impl::eval_unary(a, [](const z3::expr& x) { return -x; });
}

Expr operator!(const Expr& a) {
    return Expr::Impl::eval_unary(a, [](const z3::expr& x) { return !x; });
}

Expr operator+(const Expr& a, const Expr& b) {
    return Expr::Impl::eval_binary(a, b, [](const z3::expr& x, const z3::expr& y) { return x + y; });
}
Expr operator-(const Expr& a, const Expr& b) {
    return Expr::Impl::eval_binary(a, b, [](const z3::expr& x, const z3::expr& y) { return x - y; });
}
Expr operator*(const Expr& a, const Expr& b) {
    return Expr::Impl::eval_binary(a, b, [](const z3::expr& x, const z3::expr& y) { return x * y; });
}
Expr operator/(const Expr& a, const Expr& b) {
    return Expr::Impl::eval_binary(a, b, [](const z3::expr& x, const z3::expr& y) { return x / y; });
}

Expr operator+(const Expr& a, int b) {
    return Expr::Impl::eval_unary(a, [b](const z3::expr& x) { return x + b; });
}
Expr operator+(int a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [a](const z3::expr& y) { return a + y; });
}
Expr operator-(const Expr& a, int b) {
    return Expr::Impl::eval_unary(a, [b](const z3::expr& x) { return x - b; });
}
Expr operator-(int a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [a](const z3::expr& y) { return a - y; });
}
Expr operator*(const Expr& a, int b) {
    return Expr::Impl::eval_unary(a, [b](const z3::expr& x) { return x * b; });
}
Expr operator*(int a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [a](const z3::expr& y) { return a * y; });
}
Expr operator/(const Expr& a, int b) {
    return Expr::Impl::eval_unary(a, [b](const z3::expr& x) { return x / b; });
}
Expr operator/(int a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [a](const z3::expr& y) { return a / y; });
}

Expr operator+(const Expr& a, double b) {
    return Expr::Impl::eval_unary(a, [&](const z3::expr& x) { return x + real_const_for(Expr::Impl::ctx_holder(a)->ctx, b); });
}
Expr operator+(double a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [&](const z3::expr& y) { return real_const_for(Expr::Impl::ctx_holder(b)->ctx, a) + y; });
}
Expr operator-(const Expr& a, double b) {
    return Expr::Impl::eval_unary(a, [&](const z3::expr& x) { return x - real_const_for(Expr::Impl::ctx_holder(a)->ctx, b); });
}
Expr operator-(double a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [&](const z3::expr& y) { return real_const_for(Expr::Impl::ctx_holder(b)->ctx, a) - y; });
}
Expr operator*(const Expr& a, double b) {
    return Expr::Impl::eval_unary(a, [&](const z3::expr& x) { return x * real_const_for(Expr::Impl::ctx_holder(a)->ctx, b); });
}
Expr operator*(double a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [&](const z3::expr& y) { return real_const_for(Expr::Impl::ctx_holder(b)->ctx, a) * y; });
}
Expr operator/(const Expr& a, double b) {
    return Expr::Impl::eval_unary(a, [&](const z3::expr& x) { return x / real_const_for(Expr::Impl::ctx_holder(a)->ctx, b); });
}
Expr operator/(double a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [&](const z3::expr& y) { return real_const_for(Expr::Impl::ctx_holder(b)->ctx, a) / y; });
}

Expr operator==(const Expr& a, const Expr& b) {
    return Expr::Impl::eval_binary(a, b, [](const z3::expr& x, const z3::expr& y) {
        if (!sorts_compatible_for_eq(x, y)) {
            throw z3::exception("Sort mismatch in equality");
        }
        return x == y;
    });
}
Expr operator!=(const Expr& a, const Expr& b) {
    return Expr::Impl::eval_binary(a, b, [](const z3::expr& x, const z3::expr& y) {
        if (!sorts_compatible_for_eq(x, y)) {
            throw z3::exception("Sort mismatch in inequality");
        }
        return x != y;
    });
}
Expr operator<(const Expr& a, const Expr& b) {
    return Expr::Impl::eval_binary(a, b, [](const z3::expr& x, const z3::expr& y) { return x < y; });
}
Expr operator<=(const Expr& a, const Expr& b) {
    return Expr::Impl::eval_binary(a, b, [](const z3::expr& x, const z3::expr& y) { return x <= y; });
}
Expr operator>(const Expr& a, const Expr& b) {
    return Expr::Impl::eval_binary(a, b, [](const z3::expr& x, const z3::expr& y) { return x > y; });
}
Expr operator>=(const Expr& a, const Expr& b) {
    return Expr::Impl::eval_binary(a, b, [](const z3::expr& x, const z3::expr& y) { return x >= y; });
}

Expr operator==(const Expr& a, int b) {
    return Expr::Impl::eval_unary(a, [b](const z3::expr& x) { return x == b; });
}
Expr operator==(int a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [a](const z3::expr& y) { return a == y; });
}
Expr operator!=(const Expr& a, int b) {
    return Expr::Impl::eval_unary(a, [b](const z3::expr& x) { return x != b; });
}
Expr operator!=(int a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [a](const z3::expr& y) { return a != y; });
}
Expr operator<(const Expr& a, int b) {
    return Expr::Impl::eval_unary(a, [b](const z3::expr& x) { return x < b; });
}
Expr operator<(int a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [a](const z3::expr& y) { return a < y; });
}
Expr operator<=(const Expr& a, int b) {
    return Expr::Impl::eval_unary(a, [b](const z3::expr& x) { return x <= b; });
}
Expr operator<=(int a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [a](const z3::expr& y) { return a <= y; });
}
Expr operator>(const Expr& a, int b) {
    return Expr::Impl::eval_unary(a, [b](const z3::expr& x) { return x > b; });
}
Expr operator>(int a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [a](const z3::expr& y) { return a > y; });
}
Expr operator>=(const Expr& a, int b) {
    return Expr::Impl::eval_unary(a, [b](const z3::expr& x) { return x >= b; });
}
Expr operator>=(int a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [a](const z3::expr& y) { return a >= y; });
}

Expr operator==(const Expr& a, double b) {
    return Expr::Impl::eval_unary(a, [&](const z3::expr& x) { return x == real_const_for(Expr::Impl::ctx_holder(a)->ctx, b); });
}
Expr operator==(double a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [&](const z3::expr& y) { return real_const_for(Expr::Impl::ctx_holder(b)->ctx, a) == y; });
}
Expr operator!=(const Expr& a, double b) {
    return Expr::Impl::eval_unary(a, [&](const z3::expr& x) { return x != real_const_for(Expr::Impl::ctx_holder(a)->ctx, b); });
}
Expr operator!=(double a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [&](const z3::expr& y) { return real_const_for(Expr::Impl::ctx_holder(b)->ctx, a) != y; });
}
Expr operator<(const Expr& a, double b) {
    return Expr::Impl::eval_unary(a, [&](const z3::expr& x) { return x < real_const_for(Expr::Impl::ctx_holder(a)->ctx, b); });
}
Expr operator<(double a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [&](const z3::expr& y) { return real_const_for(Expr::Impl::ctx_holder(b)->ctx, a) < y; });
}
Expr operator<=(const Expr& a, double b) {
    return Expr::Impl::eval_unary(a, [&](const z3::expr& x) { return x <= real_const_for(Expr::Impl::ctx_holder(a)->ctx, b); });
}
Expr operator<=(double a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [&](const z3::expr& y) { return real_const_for(Expr::Impl::ctx_holder(b)->ctx, a) <= y; });
}
Expr operator>(const Expr& a, double b) {
    return Expr::Impl::eval_unary(a, [&](const z3::expr& x) { return x > real_const_for(Expr::Impl::ctx_holder(a)->ctx, b); });
}
Expr operator>(double a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [&](const z3::expr& y) { return real_const_for(Expr::Impl::ctx_holder(b)->ctx, a) > y; });
}
Expr operator>=(const Expr& a, double b) {
    return Expr::Impl::eval_unary(a, [&](const z3::expr& x) { return x >= real_const_for(Expr::Impl::ctx_holder(a)->ctx, b); });
}
Expr operator>=(double a, const Expr& b) {
    return Expr::Impl::eval_unary(b, [&](const z3::expr& y) { return real_const_for(Expr::Impl::ctx_holder(b)->ctx, a) >= y; });
}

Expr operator&&(const Expr& a, const Expr& b) {
    return Expr::Impl::eval_binary(a, b, [](const z3::expr& x, const z3::expr& y) { return x && y; });
}
Expr operator||(const Expr& a, const Expr& b) {
    return Expr::Impl::eval_binary(a, b, [](const z3::expr& x, const z3::expr& y) { return x || y; });
}

Expr implies(const Expr& a, const Expr& b) {
    return Expr::Impl::eval_binary(a, b, [](const z3::expr& x, const z3::expr& y) { return z3::implies(x, y); });
}

Expr ite(const Expr& cond, const Expr& then_e, const Expr& else_e) {
    if (!cond.m_impl->error.empty()) {
        return Expr::Impl::make_error(cond.m_impl->holder, cond.m_impl->error);
    }
    if (!then_e.m_impl->error.empty()) {
        return Expr::Impl::make_error(then_e.m_impl->holder, then_e.m_impl->error);
    }
    if (!else_e.m_impl->error.empty()) {
        return Expr::Impl::make_error(else_e.m_impl->holder, else_e.m_impl->error);
    }
    if (!cond.m_impl->expr.has_value() || !then_e.m_impl->expr.has_value() || !else_e.m_impl->expr.has_value() || !cond.m_impl->holder || !then_e.m_impl->holder || !else_e.m_impl->holder) {
        return Expr::Impl::make_error(cond.m_impl->holder, "Empty SMT expression");
    }
    if (cond.m_impl->holder.get() != then_e.m_impl->holder.get() || cond.m_impl->holder.get() != else_e.m_impl->holder.get()) {
        return Expr::Impl::make_error(cond.m_impl->holder, "Expressions belong to different Solver instances");
    }
    try {
        return Expr::Impl::make(cond.m_impl->holder, z3::ite(*cond.m_impl->expr, *then_e.m_impl->expr, *else_e.m_impl->expr));
    } catch (const z3::exception& e) {
        return Expr::Impl::make_error(cond.m_impl->holder, e.msg());
    }
}

Expr distinct(const std::vector<Expr>& exprs) {
    return Expr::Impl::eval_vec(exprs, "distinct", [](const z3::expr_vector& v) { return z3::distinct(v); });
}

Expr all_of(const std::vector<Expr>& exprs) {
    return Expr::Impl::eval_vec(exprs, "all_of", [](const z3::expr_vector& v) { return z3::mk_and(v); });
}

Expr any_of(const std::vector<Expr>& exprs) {
    return Expr::Impl::eval_vec(exprs, "any_of", [](const z3::expr_vector& v) { return z3::mk_or(v); });
}

Expr at_least_one(const std::vector<Expr>& exprs) {
    return any_of(exprs);
}

Expr at_most_one(const std::vector<Expr>& exprs) {
    return Expr::Impl::eval_vec(exprs, "at_most_one", [](const z3::expr_vector& v) { return z3::atmost(v, 1); });
}

Expr exactly_one(const std::vector<Expr>& exprs) {
    return at_least_one(exprs) && at_most_one(exprs);
}

Expr sum(const std::vector<Expr>& exprs) {
    return Expr::Impl::eval_vec(exprs, "sum", [](const z3::expr_vector& v) { return z3::sum(v); });
}

struct Solver::Impl {
    std::shared_ptr<ContextHolder> holder;
    z3::solver solver;
    std::optional<z3::model> last_model;
    std::string last_error;
    std::vector<std::string> error_stack;
    std::unordered_map<std::string, z3::expr> named_vars;
    Sort default_sort = Sort::Int;

    Impl() : holder(std::make_shared<ContextHolder>()), solver(holder->ctx), error_stack(1) {}

    void record_error(const std::string& msg) {
        if (error_stack.back().empty()) {
            error_stack.back() = msg;
        }
    }

    std::string first_error() const {
        for (const std::string& err : error_stack) {
            if (!err.empty()) {
                return err;
            }
        }
        return {};
    }

    z3::expr register_var(const std::string& name, z3::expr e) {
        auto [it, inserted] = named_vars.emplace(name, e);
        if (!inserted) {
            it->second = e;
        }
        return e;
    }

    z3::expr get_or_create_var(const std::string& name, Sort fallback_sort) {
        auto it = named_vars.find(name);
        if (it != named_vars.end()) {
            return it->second;
        }
        switch (fallback_sort) {
        case Sort::Bool:
            return register_var(name, holder->ctx.bool_const(name.c_str()));
        case Sort::Real:
            return register_var(name, holder->ctx.real_const(name.c_str()));
        case Sort::Int:
        default:
            return register_var(name, holder->ctx.int_const(name.c_str()));
        }
    }

    // -------------------------------------------------------------------------
    // Level 1: Infix Math / Wolfram-style DSL Parser
    // -------------------------------------------------------------------------
    struct Token {
        enum class Kind { End, Int, Real, Ident, Plus, Minus, Star, Slash, Percent, Caret, LParen, RParen, Comma, Eq, Neq, Lt, Le, Gt, Ge, And, Or, Not, Implies, Iff };
        Kind kind = Kind::End;
        std::string text;
        std::int64_t int_val = 0;
    };

    struct Parser {
        Impl& impl;
        std::vector<Token> tokens;
        std::size_t pos = 0;

        explicit Parser(Impl& owner, std::string_view src) : impl(owner) {
            tokenize(src);
        }

        const Token& peek(std::size_t offset = 0) const {
            const std::size_t idx = pos + offset;
            return idx < tokens.size() ? tokens[idx] : tokens.back();
        }

        const Token& advance() {
            const Token& cur = peek();
            if (pos + 1 < tokens.size()) {
                ++pos;
            }
            return cur;
        }

        bool match(Token::Kind k) {
            if (peek().kind == k) {
                advance();
                return true;
            }
            return false;
        }

        void tokenize(std::string_view src) {
            std::size_t i = 0;
            while (i < src.size()) {
                const char c = src[i];
                if (std::isspace(static_cast<unsigned char>(c))) {
                    ++i;
                    continue;
                }

                // Numbers (Int or Real)
                if (std::isdigit(static_cast<unsigned char>(c)) || (c == '.' && i + 1 < src.size() && std::isdigit(static_cast<unsigned char>(src[i + 1])))) {
                    const std::size_t start = i;
                    bool is_real = false;
                    while (i < src.size() && std::isdigit(static_cast<unsigned char>(src[i]))) {
                        ++i;
                    }
                    if (i < src.size() && src[i] == '.' && i + 1 < src.size() && std::isdigit(static_cast<unsigned char>(src[i + 1]))) {
                        is_real = true;
                        ++i;
                        while (i < src.size() && std::isdigit(static_cast<unsigned char>(src[i]))) {
                            ++i;
                        }
                    }
                    if (i < src.size() && (src[i] == 'e' || src[i] == 'E')) {
                        std::size_t j = i + 1;
                        if (j < src.size() && (src[j] == '+' || src[j] == '-')) {
                            ++j;
                        }
                        if (j < src.size() && std::isdigit(static_cast<unsigned char>(src[j]))) {
                            is_real = true;
                            i = j;
                            while (i < src.size() && std::isdigit(static_cast<unsigned char>(src[i]))) {
                                ++i;
                            }
                        }
                    }
                    const std::string num_str(src.substr(start, i - start));
                    Token tok;
                    tok.text = num_str;
                    if (is_real) {
                        tok.kind = Token::Kind::Real;
                    } else {
                        tok.kind = Token::Kind::Int;
                        tok.int_val = std::stoll(num_str);
                    }
                    tokens.push_back(std::move(tok));
                    continue;
                }

                // Identifiers & keyword operators
                if (is_ident_start(c)) {
                    const std::size_t start = i;
                    while (i < src.size() && is_ident_char(src[i])) {
                        ++i;
                    }
                    const std::string word(src.substr(start, i - start));
                    const std::string lw = to_lower_ascii(word);
                    if (lw == "and") {
                        tokens.push_back({Token::Kind::And, word, 0});
                    } else if (lw == "or") {
                        tokens.push_back({Token::Kind::Or, word, 0});
                    } else if (lw == "not") {
                        tokens.push_back({Token::Kind::Not, word, 0});
                    } else if (lw == "implies") {
                        tokens.push_back({Token::Kind::Implies, word, 0});
                    } else if (lw == "iff") {
                        tokens.push_back({Token::Kind::Iff, word, 0});
                    } else {
                        tokens.push_back({Token::Kind::Ident, word, 0});
                    }
                    continue;
                }

                // Multi-character operators
                auto starts_with = [&](std::string_view op) {
                    return i + op.size() <= src.size() && src.substr(i, op.size()) == op;
                };
                if (starts_with("<=>")) {
                    tokens.push_back({Token::Kind::Iff, "<=>", 0});
                    i += 3;
                    continue;
                }
                if (starts_with("=>")) {
                    tokens.push_back({Token::Kind::Implies, "=>", 0});
                    i += 2;
                    continue;
                }
                if (starts_with("->")) {
                    tokens.push_back({Token::Kind::Implies, "->", 0});
                    i += 2;
                    continue;
                }
                if (starts_with("==")) {
                    tokens.push_back({Token::Kind::Eq, "==", 0});
                    i += 2;
                    continue;
                }
                if (starts_with("!=") || starts_with("<>")) {
                    tokens.push_back({Token::Kind::Neq, std::string(src.substr(i, 2)), 0});
                    i += 2;
                    continue;
                }
                if (starts_with("<=")) {
                    tokens.push_back({Token::Kind::Le, "<=", 0});
                    i += 2;
                    continue;
                }
                if (starts_with(">=")) {
                    tokens.push_back({Token::Kind::Ge, ">=", 0});
                    i += 2;
                    continue;
                }
                if (starts_with("&&")) {
                    tokens.push_back({Token::Kind::And, "&&", 0});
                    i += 2;
                    continue;
                }
                if (starts_with("||")) {
                    tokens.push_back({Token::Kind::Or, "||", 0});
                    i += 2;
                    continue;
                }

                // Single-character punctuation/operators
                ++i;
                switch (c) {
                case '+':
                    tokens.push_back({Token::Kind::Plus, "+", 0});
                    break;
                case '-':
                    tokens.push_back({Token::Kind::Minus, "-", 0});
                    break;
                case '*':
                    tokens.push_back({Token::Kind::Star, "*", 0});
                    break;
                case '/':
                    tokens.push_back({Token::Kind::Slash, "/", 0});
                    break;
                case '%':
                    tokens.push_back({Token::Kind::Percent, "%", 0});
                    break;
                case '^':
                    tokens.push_back({Token::Kind::Caret, "^", 0});
                    break;
                case '(':
                    tokens.push_back({Token::Kind::LParen, "(", 0});
                    break;
                case ')':
                    tokens.push_back({Token::Kind::RParen, ")", 0});
                    break;
                case ',':
                    tokens.push_back({Token::Kind::Comma, ",", 0});
                    break;
                case '=':
                    tokens.push_back({Token::Kind::Eq, "=", 0});
                    break;
                case '<':
                    tokens.push_back({Token::Kind::Lt, "<", 0});
                    break;
                case '>':
                    tokens.push_back({Token::Kind::Gt, ">", 0});
                    break;
                case '!':
                    tokens.push_back({Token::Kind::Not, "!", 0});
                    break;
                default:
                    throw std::runtime_error(std::string("Unexpected character '") + c + "' in expression");
                }
            }
            tokens.push_back({Token::Kind::End, "", 0});
        }

        z3::expr parse_all(Sort hint_sort) {
            z3::expr e = parse_iff(hint_sort);
            if (peek().kind != Token::Kind::End) {
                throw std::runtime_error("Unexpected token '" + peek().text + "'");
            }
            return e;
        }

        z3::expr parse_iff(Sort hint_sort) {
            z3::expr lhs = parse_implies(hint_sort);
            while (match(Token::Kind::Iff)) {
                z3::expr rhs = parse_implies(Sort::Bool);
                lhs = (lhs == rhs);
            }
            return lhs;
        }

        z3::expr parse_implies(Sort hint_sort) {
            z3::expr lhs = parse_or(hint_sort);
            if (match(Token::Kind::Implies)) {
                z3::expr rhs = parse_implies(Sort::Bool);
                return z3::implies(lhs, rhs);
            }
            return lhs;
        }

        z3::expr parse_or(Sort hint_sort) {
            z3::expr lhs = parse_and(hint_sort);
            while (match(Token::Kind::Or)) {
                z3::expr rhs = parse_and(Sort::Bool);
                lhs = (lhs || rhs);
            }
            return lhs;
        }

        z3::expr parse_and(Sort hint_sort) {
            z3::expr lhs = parse_cmp(hint_sort);
            while (match(Token::Kind::And)) {
                z3::expr rhs = parse_cmp(Sort::Bool);
                lhs = (lhs && rhs);
            }
            return lhs;
        }

        static bool is_cmp_op(Token::Kind k) {
            return k == Token::Kind::Eq || k == Token::Kind::Neq || k == Token::Kind::Lt || k == Token::Kind::Le || k == Token::Kind::Gt || k == Token::Kind::Ge;
        }

        z3::expr apply_cmp(Token::Kind op, const z3::expr& a, const z3::expr& b) {
            switch (op) {
            case Token::Kind::Eq:
                if (!sorts_compatible_for_eq(a, b)) {
                    throw std::runtime_error("Sort mismatch in equality");
                }
                return a == b;
            case Token::Kind::Neq:
                if (!sorts_compatible_for_eq(a, b)) {
                    throw std::runtime_error("Sort mismatch in inequality");
                }
                return a != b;
            case Token::Kind::Lt:
                return a < b;
            case Token::Kind::Le:
                return a <= b;
            case Token::Kind::Gt:
                return a > b;
            case Token::Kind::Ge:
                return a >= b;
            default:
                throw std::runtime_error("Internal comparison operator error");
            }
        }

        z3::expr parse_cmp(Sort hint_sort) {
            const bool followed_by_logic = [&]() {
                // If top-level token after bare ident is boolean logic, hint Bool
                return false;
            }();
            (void)followed_by_logic;

            const Sort arith_hint =
                (hint_sort == Sort::Bool && peek().kind == Token::Kind::Ident && peek(1).kind != Token::Kind::LParen &&
                 (peek(1).kind == Token::Kind::And || peek(1).kind == Token::Kind::Or || peek(1).kind == Token::Kind::Implies || peek(1).kind == Token::Kind::Iff || peek(1).kind == Token::Kind::End))
                    ? Sort::Bool
                    : impl.default_sort;

            z3::expr lhs = parse_add(arith_hint);
            if (!is_cmp_op(peek().kind)) {
                return lhs;
            }

            // Support chained comparisons: 0 <= x < y <= 10
            z3::expr acc = impl.holder->ctx.bool_val(true);
            bool first = true;
            z3::expr prev = lhs;
            while (is_cmp_op(peek().kind)) {
                const Token::Kind op = advance().kind;
                const Sort rhs_hint = (prev.is_bool() && (op == Token::Kind::Eq || op == Token::Kind::Neq)) ? Sort::Bool : impl.default_sort;
                z3::expr rhs = parse_add(rhs_hint);
                z3::expr cond = apply_cmp(op, prev, rhs);
                acc = first ? cond : (acc && cond);
                first = false;
                prev = rhs;
            }
            return acc;
        }

        z3::expr parse_add(Sort hint_sort) {
            z3::expr lhs = parse_mul(hint_sort);
            while (peek().kind == Token::Kind::Plus || peek().kind == Token::Kind::Minus) {
                const Token::Kind op = advance().kind;
                z3::expr rhs = parse_mul(impl.default_sort);
                lhs = (op == Token::Kind::Plus) ? (lhs + rhs) : (lhs - rhs);
            }
            return lhs;
        }

        z3::expr parse_mul(Sort hint_sort) {
            z3::expr lhs = parse_unary(hint_sort);
            for (;;) {
                if (match(Token::Kind::Star)) {
                    z3::expr rhs = parse_unary(impl.default_sort);
                    lhs = (lhs * rhs);
                } else if (match(Token::Kind::Slash)) {
                    z3::expr rhs = parse_unary(impl.default_sort);
                    lhs = (lhs / rhs);
                } else if (match(Token::Kind::Percent)) {
                    z3::expr rhs = parse_unary(impl.default_sort);
                    lhs = z3::mod(lhs, rhs);
                } else if (lhs.is_numeral() && (peek().kind == Token::Kind::Ident || peek().kind == Token::Kind::LParen)) {
                    // Implicit multiplication: 2x, 3(x + 1)
                    z3::expr rhs = parse_pow(impl.default_sort);
                    lhs = (lhs * rhs);
                } else {
                    break;
                }
            }
            return lhs;
        }

        z3::expr parse_unary(Sort hint_sort) {
            if (match(Token::Kind::Minus)) {
                return -parse_unary(impl.default_sort);
            }
            if (match(Token::Kind::Plus)) {
                return parse_unary(impl.default_sort);
            }
            if (match(Token::Kind::Not)) {
                return !parse_unary(Sort::Bool);
            }
            return parse_pow(hint_sort);
        }

        z3::expr parse_pow(Sort hint_sort) {
            z3::expr base = parse_primary(hint_sort);
            if (match(Token::Kind::Caret)) {
                if (peek().kind == Token::Kind::Int && peek().int_val >= 0 && peek().int_val <= 16) {
                    const std::int64_t exp_val = advance().int_val;
                    if (peek().kind == Token::Kind::Caret) {
                        // Right-associative chain: fall back to general pw
                        z3::expr exp_rhs = parse_unary(impl.default_sort);
                        return z3::pw(base, z3::pw(impl.holder->ctx.int_val(static_cast<int>(exp_val)), exp_rhs));
                    }
                    if (exp_val == 0) {
                        return base.is_real() ? impl.holder->ctx.real_val(1) : impl.holder->ctx.int_val(1);
                    }
                    z3::expr prod = base;
                    for (std::int64_t k = 1; k < exp_val; ++k) {
                        prod = prod * base;
                    }
                    return prod;
                }
                z3::expr exp_e = parse_unary(impl.default_sort);
                return z3::pw(base, exp_e);
            }
            return base;
        }

        z3::expr parse_primary(Sort hint_sort) {
            const Token& tok = peek();
            if (tok.kind == Token::Kind::Int) {
                advance();
                return impl.holder->ctx.int_val(tok.text.c_str());
            }
            if (tok.kind == Token::Kind::Real) {
                advance();
                return impl.holder->ctx.real_val(tok.text.c_str());
            }
            if (match(Token::Kind::LParen)) {
                z3::expr inner = parse_iff(hint_sort);
                if (!match(Token::Kind::RParen)) {
                    throw std::runtime_error("Expected ')'");
                }
                return inner;
            }
            if (tok.kind == Token::Kind::Ident) {
                const std::string name = advance().text;
                const std::string lname = to_lower_ascii(name);

                if (lname == "true") {
                    return impl.holder->ctx.bool_val(true);
                }
                if (lname == "false") {
                    return impl.holder->ctx.bool_val(false);
                }

                if (match(Token::Kind::LParen)) {
                    return parse_call(lname);
                }

                return impl.get_or_create_var(name, hint_sort);
            }
            throw std::runtime_error(tok.kind == Token::Kind::End ? "Unexpected end of expression" : ("Unexpected token '" + tok.text + "'"));
        }

        std::vector<z3::expr> parse_arg_list(Sort arg_hint) {
            std::vector<z3::expr> args;
            if (peek().kind == Token::Kind::RParen) {
                advance();
                return args;
            }
            for (;;) {
                args.push_back(parse_iff(arg_hint));
                if (match(Token::Kind::Comma)) {
                    continue;
                }
                if (!match(Token::Kind::RParen)) {
                    throw std::runtime_error("Expected ',' or ')' in function call");
                }
                break;
            }
            return args;
        }

        z3::expr parse_call(const std::string& fn) {
            const bool bool_args = (fn == "all_of" || fn == "and" || fn == "any_of" || fn == "or" || fn == "at_most_one" || fn == "at_least_one" || fn == "exactly_one");
            std::vector<z3::expr> args = parse_arg_list(bool_args ? Sort::Bool : impl.default_sort);

            auto make_vec = [&]() {
                z3::expr_vector vec(impl.holder->ctx);
                for (const z3::expr& a : args) {
                    vec.push_back(a);
                }
                return vec;
            };

            if (fn == "distinct") {
                if (args.empty()) {
                    throw std::runtime_error("distinct() requires at least 1 argument");
                }
                return z3::distinct(make_vec());
            }
            if (fn == "all_of" || fn == "and") {
                if (args.empty()) {
                    throw std::runtime_error(fn + "() requires at least 1 argument");
                }
                return z3::mk_and(make_vec());
            }
            if (fn == "any_of" || fn == "or" || fn == "at_least_one") {
                if (args.empty()) {
                    throw std::runtime_error(fn + "() requires at least 1 argument");
                }
                return z3::mk_or(make_vec());
            }
            if (fn == "at_most_one") {
                if (args.empty()) {
                    throw std::runtime_error("at_most_one() requires at least 1 argument");
                }
                return z3::atmost(make_vec(), 1);
            }
            if (fn == "exactly_one") {
                if (args.empty()) {
                    throw std::runtime_error("exactly_one() requires at least 1 argument");
                }
                z3::expr_vector vec = make_vec();
                return z3::mk_or(vec) && z3::atmost(vec, 1);
            }
            if (fn == "sum") {
                if (args.empty()) {
                    throw std::runtime_error("sum() requires at least 1 argument");
                }
                return z3::sum(make_vec());
            }
            if (fn == "ite" || fn == "if") {
                if (args.size() != 3) {
                    throw std::runtime_error(fn + "() requires 3 arguments (cond, then, else)");
                }
                return z3::ite(args[0], args[1], args[2]);
            }
            if (fn == "implies") {
                if (args.size() != 2) {
                    throw std::runtime_error("implies() requires 2 arguments");
                }
                return z3::implies(args[0], args[1]);
            }
            if (fn == "abs") {
                if (args.size() != 1) {
                    throw std::runtime_error("abs() requires 1 argument");
                }
                return z3::ite(args[0] >= 0, args[0], -args[0]);
            }
            if (fn == "min" || fn == "max") {
                if (args.empty()) {
                    throw std::runtime_error(fn + "() requires at least 1 argument");
                }
                z3::expr acc = args[0];
                for (std::size_t k = 1; k < args.size(); ++k) {
                    acc = (fn == "min") ? z3::ite(args[k] < acc, args[k], acc) : z3::ite(args[k] > acc, args[k], acc);
                }
                return acc;
            }
            if (fn == "mod") {
                if (args.size() != 2) {
                    throw std::runtime_error("mod() requires 2 arguments");
                }
                return z3::mod(args[0], args[1]);
            }
            if (fn == "is_int") {
                if (args.size() != 1) {
                    throw std::runtime_error("is_int() requires 1 argument");
                }
                return z3::is_int(args[0]);
            }

            throw std::runtime_error("Unknown function '" + fn + "'");
        }
    };

    z3::expr parse_dsl_expr(std::string_view src, Sort hint_sort) {
        Parser p(*this, src);
        return p.parse_all(hint_sort);
    }

    // -------------------------------------------------------------------------
    // Level 2: Controlled English Statement Handler
    // -------------------------------------------------------------------------
    void declare_vars(const std::vector<std::string>& names, const ParsedSort& ps) {
        if (names.empty()) {
            throw std::runtime_error("Missing variable name in declaration");
        }
        for (const std::string& name : names) {
            if (!is_valid_ident(name)) {
                throw std::runtime_error("Invalid variable identifier '" + name + "'");
            }
            auto it = named_vars.find(name);
            if (it != named_vars.end()) {
                const z3::sort s = it->second.get_sort();
                if (ps.bv_bits > 0) {
                    if (!s.is_bv() || s.bv_size() != ps.bv_bits) {
                        throw std::runtime_error("Variable '" + name + "' already declared with a different sort");
                    }
                    continue;
                }
                if (ps.sort == Sort::Int && s.is_real()) {
                    solver.add(z3::is_int(it->second));
                    continue;
                }
                if ((ps.sort == Sort::Int && s.is_int()) || (ps.sort == Sort::Real && s.is_real()) || (ps.sort == Sort::Bool && s.is_bool())) {
                    continue;
                }
                throw std::runtime_error("Variable '" + name + "' already declared with a different sort");
            }

            if (ps.bv_bits > 0) {
                register_var(name, holder->ctx.bv_const(name.c_str(), ps.bv_bits));
            } else if (ps.sort == Sort::Bool) {
                register_var(name, holder->ctx.bool_const(name.c_str()));
            } else if (ps.sort == Sort::Real) {
                register_var(name, holder->ctx.real_const(name.c_str()));
            } else {
                register_var(name, holder->ctx.int_const(name.c_str()));
            }
        }
    }

    z3::expr parse_statement_expr(const std::string& stmt, Sort hint_sort) {
        const std::string norm = collapse_spaces(stmt);
        const std::string lower = to_lower_ascii(norm);

        // Conditional: "if <cond> then <then> [else <else>]"
        if (lower.rfind("if ", 0) == 0) {
            std::string after_if = trim_sv(std::string_view(norm).substr(3));
            std::string cond_str;
            std::string rest_str;
            if (split_top_level_keyword(after_if, "then", cond_str, rest_str)) {
                std::string then_str;
                std::string else_str;
                z3::expr cond_e = parse_statement_expr(cond_str, Sort::Bool);
                if (split_top_level_keyword(rest_str, "else", then_str, else_str)) {
                    z3::expr then_e = parse_statement_expr(then_str, hint_sort);
                    z3::expr else_e = parse_statement_expr(else_str, hint_sort);
                    return z3::ite(cond_e, then_e, else_e);
                }
                z3::expr conseq_e = parse_statement_expr(rest_str, Sort::Bool);
                return z3::implies(cond_e, conseq_e);
            }
        }

        // Cardinality English prefixes:
        // "all different ...", "at most one of ...", "at least one of ...", "exactly one of ..."
        auto parse_card_list = [&](const std::string& rest, int mode) -> z3::expr {
            std::vector<std::string> items = split_top_level_items(rest);
            if (items.empty()) {
                throw std::runtime_error("Expected at least one expression");
            }
            z3::expr_vector vec(holder->ctx);
            const Sort item_hint = (mode == 0) ? default_sort : Sort::Bool;
            for (const std::string& item : items) {
                vec.push_back(parse_statement_expr(item, item_hint));
            }
            if (mode == 0) {
                return z3::distinct(vec);
            }
            if (mode == 1) {
                return z3::atmost(vec, 1);
            }
            if (mode == 2) {
                return z3::mk_or(vec);
            }
            return z3::mk_or(vec) && z3::atmost(vec, 1);
        };

        if (lower.rfind("all different ", 0) == 0) {
            return parse_card_list(norm.substr(14), 0);
        }
        if (lower.rfind("at most one of ", 0) == 0) {
            return parse_card_list(norm.substr(15), 1);
        }
        if (lower.rfind("at least one of ", 0) == 0) {
            return parse_card_list(norm.substr(16), 2);
        }
        if (lower.rfind("exactly one of ", 0) == 0) {
            return parse_card_list(norm.substr(15), 3);
        }

        // "<expr> is between <a> and <b>" (or "between <a> and <b>") -> a <= expr && expr <= b
        {
            std::string lhs;
            std::string rhs;
            if (split_top_level_keyword(norm, "is in between of", lhs, rhs) || split_top_level_keyword(norm, "is between", lhs, rhs) || split_top_level_keyword(norm, "between", lhs, rhs)) {
                std::string lo_str;
                std::string hi_str;
                if (split_top_level_keyword(rhs, "and", lo_str, hi_str)) {
                    z3::expr target = parse_dsl_expr(rewrite_english_comparators(lhs), default_sort);
                    z3::expr lo = parse_dsl_expr(rewrite_english_comparators(lo_str), default_sort);
                    z3::expr hi = parse_dsl_expr(rewrite_english_comparators(hi_str), default_sort);
                    return (lo <= target) && (target <= hi);
                }
            }
        }

        // "<expr> is midpoint of <a> and <b>"  ->  2 * expr == a + b
        {
            std::string lhs;
            std::string rhs;
            if (split_top_level_keyword(norm, "is midpoint of", lhs, rhs) || split_top_level_keyword(norm, "midpoint of", lhs, rhs)) {
                std::string a_str;
                std::string b_str;
                if (split_top_level_keyword(rhs, "and", a_str, b_str)) {
                    z3::expr target = parse_dsl_expr(rewrite_english_comparators(lhs), default_sort);
                    z3::expr a = parse_dsl_expr(rewrite_english_comparators(a_str), default_sort);
                    z3::expr b = parse_dsl_expr(rewrite_english_comparators(b_str), default_sort);
                    return (2 * target) == (a + b);
                }
            }
        }

        // Unary numeric predicates: "<expr> is positive|negative|non-negative|non-positive|even|odd"
        struct SuffixPred {
            const char* suffix;
            int op;
        };
        static constexpr SuffixPred kSuffixes[] = {
            {" is positive", 0}, {" is negative", 1}, {" is non-negative", 2}, {" is nonnegative", 2}, {" is non-positive", 3}, {" is nonpositive", 3}, {" is even", 4}, {" is odd", 5},
        };
        for (const SuffixPred& sp : kSuffixes) {
            const std::size_t slen = std::char_traits<char>::length(sp.suffix);
            if (lower.size() > slen && lower.compare(lower.size() - slen, slen, sp.suffix) == 0) {
                const std::string lhs_str = trim_sv(std::string_view(norm).substr(0, norm.size() - slen));
                z3::expr lhs = parse_dsl_expr(rewrite_english_comparators(lhs_str), default_sort);
                switch (sp.op) {
                case 0:
                    return lhs > 0;
                case 1:
                    return lhs < 0;
                case 2:
                    return lhs >= 0;
                case 3:
                    return lhs <= 0;
                case 4:
                    return z3::mod(lhs, holder->ctx.int_val(2)) == 0;
                case 5:
                    return z3::mod(lhs, holder->ctx.int_val(2)) == 1;
                }
            }
        }

        // Fall back to math DSL (with English comparators rewritten)
        const std::string rewritten = rewrite_english_comparators(norm);
        return parse_dsl_expr(rewritten, hint_sort);
    }

    // Returns true if the statement was handled as a variable/domain declaration.
    bool try_handle_declaration(const std::string& norm) {
        static constexpr const char* kDeclKws[] = {
            "belongs to", "belong to", "belongsto", "belongto", "is an", "is a", "are", "in",
        };
        for (const char* kw : kDeclKws) {
            std::string lhs;
            std::string rhs;
            if (split_top_level_keyword(norm, kw, lhs, rhs)) {
                const ParsedSort ps = parse_sort_name(rhs);
                if (ps.valid) {
                    const std::vector<std::string> names = split_top_level_items(lhs);
                    declare_vars(names, ps);
                    return true;
                }
            }
        }

        // "<vars> : <Type>"
        const std::size_t colon = norm.find(':');
        if (colon != std::string::npos) {
            const std::string lhs = trim_sv(std::string_view(norm).substr(0, colon));
            const std::string rhs = trim_sv(std::string_view(norm).substr(colon + 1));
            const ParsedSort ps = parse_sort_name(rhs);
            if (ps.valid) {
                const std::vector<std::string> names = split_top_level_items(lhs);
                declare_vars(names, ps);
                return true;
            }
        }
        return false;
    }

    void add_dsl(std::string_view text) {
        const std::vector<std::string> stmts = split_statements(text);
        if (stmts.empty()) {
            return;
        }
        for (const std::string& raw : stmts) {
            const std::string norm = collapse_spaces(raw);
            if (norm.empty()) {
                continue;
            }
            try {
                if (try_handle_declaration(norm)) {
                    continue;
                }
                z3::expr e = parse_statement_expr(norm, Sort::Bool);
                solver.add(e);
            } catch (const z3::exception& ex) {
                record_error(ex.msg());
            } catch (const std::exception& ex) {
                record_error(ex.what());
            }
        }
    }
};

Solver::Solver() : m_impl(std::make_unique<Impl>()) {}

Solver::~Solver() = default;
Solver::Solver(Solver&&) noexcept = default;
Solver& Solver::operator=(Solver&&) noexcept = default;

void Solver::set_default_sort(Sort sort) {
    m_impl->default_sort = sort;
}

Expr Solver::bool_var(const std::string& name) {
    return Expr::Impl::make(m_impl->holder, m_impl->register_var(name, m_impl->holder->ctx.bool_const(name.c_str())));
}

Expr Solver::int_var(const std::string& name) {
    return Expr::Impl::make(m_impl->holder, m_impl->register_var(name, m_impl->holder->ctx.int_const(name.c_str())));
}

Expr Solver::real_var(const std::string& name) {
    return Expr::Impl::make(m_impl->holder, m_impl->register_var(name, m_impl->holder->ctx.real_const(name.c_str())));
}

Expr Solver::bv_var(const std::string& name, unsigned bits) {
    return Expr::Impl::make(m_impl->holder, m_impl->register_var(name, m_impl->holder->ctx.bv_const(name.c_str(), bits)));
}

Expr Solver::bool_val(bool v) {
    return Expr::Impl::make(m_impl->holder, m_impl->holder->ctx.bool_val(v));
}

Expr Solver::int_val(std::int64_t v) {
    return Expr::Impl::make(m_impl->holder, m_impl->holder->ctx.int_val(std::to_string(v).c_str()));
}

Expr Solver::real_val(double v) {
    return Expr::Impl::make(m_impl->holder, real_const_for(m_impl->holder->ctx, v));
}

Expr Solver::bv_val(std::uint64_t v, unsigned bits) {
    return Expr::Impl::make(m_impl->holder, m_impl->holder->ctx.bv_val(std::to_string(v).c_str(), bits));
}

bool Solver::has_var(const std::string& name) const {
    return m_impl->named_vars.find(name) != m_impl->named_vars.end();
}

Expr Solver::var(const std::string& name) const {
    auto it = m_impl->named_vars.find(name);
    if (it == m_impl->named_vars.end()) {
        return Expr::Impl::make_error(m_impl->holder, "Unknown variable '" + name + "'");
    }
    return Expr::Impl::make(m_impl->holder, it->second);
}

Expr Solver::expr(std::string_view dsl) {
    const std::string norm = collapse_spaces(dsl);
    if (norm.empty()) {
        return Expr::Impl::make_error(m_impl->holder, "Empty DSL expression");
    }
    try {
        return Expr::Impl::make(m_impl->holder, m_impl->parse_statement_expr(norm, m_impl->default_sort));
    } catch (const z3::exception& ex) {
        return Expr::Impl::make_error(m_impl->holder, ex.msg());
    } catch (const std::exception& ex) {
        return Expr::Impl::make_error(m_impl->holder, ex.what());
    }
}

void Solver::add(const Expr& constraint) {
    if (!constraint.m_impl->error.empty()) {
        m_impl->record_error(constraint.m_impl->error);
        return;
    }
    if (!constraint.m_impl->expr.has_value()) {
        m_impl->record_error("Empty SMT expression");
        return;
    }
    if (constraint.m_impl->holder.get() != m_impl->holder.get()) {
        m_impl->record_error("Constraint belongs to a different Solver instance");
        return;
    }
    try {
        m_impl->solver.add(*constraint.m_impl->expr);
    } catch (const z3::exception& e) {
        m_impl->record_error(e.msg());
    }
}

void Solver::add(std::string_view dsl) {
    m_impl->add_dsl(dsl);
}

void Solver::push() {
    m_impl->solver.push();
    m_impl->error_stack.emplace_back();
}

void Solver::pop() {
    m_impl->solver.pop();
    if (m_impl->error_stack.size() > 1) {
        m_impl->error_stack.pop_back();
    } else {
        m_impl->error_stack[0].clear();
    }
    m_impl->last_model.reset();
}

void Solver::reset() {
    m_impl->solver.reset();
    m_impl->error_stack.assign(1, std::string{});
    m_impl->named_vars.clear();
    m_impl->last_model.reset();
    m_impl->last_error.clear();
}

void Solver::set_timeout(unsigned ms) {
    m_impl->solver.set("timeout", ms);
}

void Solver::interrupt() {
    m_impl->holder->ctx.interrupt();
}

const std::string& Solver::last_error() const {
    return m_impl->last_error;
}

Status Solver::solve() {
    m_impl->last_error = m_impl->first_error();
    if (!m_impl->last_error.empty()) {
        m_impl->last_model.reset();
        return Status::Error;
    }
    try {
        const z3::check_result res = m_impl->solver.check();
        if (res == z3::sat) {
            m_impl->last_model.emplace(m_impl->solver.get_model());
            return Status::Sat;
        }
        m_impl->last_model.reset();
        return (res == z3::unsat) ? Status::Unsat : Status::Unknown;
    } catch (const z3::exception& e) {
        m_impl->last_model.reset();
        m_impl->last_error = e.msg();
        return Status::Error;
    }
}

Status Solver::solve(const std::vector<Expr>& assumptions) {
    m_impl->last_error = m_impl->first_error();
    if (!m_impl->last_error.empty()) {
        m_impl->last_model.reset();
        return Status::Error;
    }
    try {
        z3::expr_vector vec(m_impl->holder->ctx);
        for (const Expr& a : assumptions) {
            if (!a.m_impl->error.empty()) {
                m_impl->last_model.reset();
                m_impl->last_error = a.m_impl->error;
                return Status::Error;
            }
            if (!a.m_impl->expr.has_value()) {
                m_impl->last_model.reset();
                m_impl->last_error = "Empty SMT assumption";
                return Status::Error;
            }
            if (a.m_impl->holder.get() != m_impl->holder.get()) {
                m_impl->last_model.reset();
                m_impl->last_error = "Assumption belongs to a different Solver instance";
                return Status::Error;
            }
            vec.push_back(*a.m_impl->expr);
        }
        const z3::check_result res = m_impl->solver.check(vec);
        if (res == z3::sat) {
            m_impl->last_model.emplace(m_impl->solver.get_model());
            return Status::Sat;
        }
        m_impl->last_model.reset();
        return (res == z3::unsat) ? Status::Unsat : Status::Unknown;
    } catch (const z3::exception& e) {
        m_impl->last_model.reset();
        m_impl->last_error = e.msg();
        return Status::Error;
    }
}

bool Solver::get_bool(const Expr& e) const {
    if (!m_impl->last_model.has_value()) {
        throw std::runtime_error("Solver::get_bool called without a SAT model");
    }
    if (!e.m_impl->error.empty()) {
        throw std::runtime_error(e.m_impl->error);
    }
    if (!e.m_impl->expr.has_value()) {
        throw std::runtime_error("Solver::get_bool called with invalid expression");
    }
    try {
        const z3::expr val = m_impl->last_model->eval(*e.m_impl->expr, true);
        if (!val.is_true() && !val.is_false()) {
            throw std::runtime_error("Solver::get_bool: expression did not evaluate to a concrete bool");
        }
        return val.is_true();
    } catch (const z3::exception& ex) {
        throw std::runtime_error(ex.msg());
    }
}

std::int64_t Solver::get_int(const Expr& e) const {
    if (!m_impl->last_model.has_value()) {
        throw std::runtime_error("Solver::get_int called without a SAT model");
    }
    if (!e.m_impl->error.empty()) {
        throw std::runtime_error(e.m_impl->error);
    }
    if (!e.m_impl->expr.has_value()) {
        throw std::runtime_error("Solver::get_int called with invalid expression");
    }
    try {
        const z3::expr val = m_impl->last_model->eval(*e.m_impl->expr, true);
        if (!val.is_numeral()) {
            throw std::runtime_error("Solver::get_int: expression did not evaluate to a numeral");
        }
        return val.get_numeral_int64();
    } catch (const z3::exception& ex) {
        throw std::runtime_error(ex.msg());
    }
}

double Solver::get_real(const Expr& e) const {
    if (!m_impl->last_model.has_value()) {
        throw std::runtime_error("Solver::get_real called without a SAT model");
    }
    if (!e.m_impl->error.empty()) {
        throw std::runtime_error(e.m_impl->error);
    }
    if (!e.m_impl->expr.has_value()) {
        throw std::runtime_error("Solver::get_real called with invalid expression");
    }
    try {
        const z3::expr val = m_impl->last_model->eval(*e.m_impl->expr, true);
        if (!val.is_numeral()) {
            throw std::runtime_error("Solver::get_real: expression did not evaluate to a numeral");
        }
        return Z3_get_numeral_double(m_impl->holder->ctx, val);
    } catch (const z3::exception& ex) {
        throw std::runtime_error(ex.msg());
    }
}

std::uint64_t Solver::get_bv(const Expr& e) const {
    if (!m_impl->last_model.has_value()) {
        throw std::runtime_error("Solver::get_bv called without a SAT model");
    }
    if (!e.m_impl->error.empty()) {
        throw std::runtime_error(e.m_impl->error);
    }
    if (!e.m_impl->expr.has_value()) {
        throw std::runtime_error("Solver::get_bv called with invalid expression");
    }
    try {
        const z3::expr val = m_impl->last_model->eval(*e.m_impl->expr, true);
        if (!val.is_numeral()) {
            throw std::runtime_error("Solver::get_bv: expression did not evaluate to a numeral");
        }
        return val.get_numeral_uint64();
    } catch (const z3::exception& ex) {
        throw std::runtime_error(ex.msg());
    }
}

bool Solver::get_bool(const std::string& name) const {
    return get_bool(var(name));
}

std::int64_t Solver::get_int(const std::string& name) const {
    return get_int(var(name));
}

double Solver::get_real(const std::string& name) const {
    return get_real(var(name));
}

std::uint64_t Solver::get_bv(const std::string& name) const {
    return get_bv(var(name));
}

std::string Solver::model_string() const {
    if (!m_impl->last_model.has_value()) {
        return {};
    }
    std::ostringstream oss;
    oss << *m_impl->last_model;
    return oss.str();
}

} // namespace viz::smt
