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

#include <iomanip>
#include <optional>
#include <sstream>
#include <stdexcept>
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
};

Solver::Solver() : m_impl(std::make_unique<Impl>()) {}

Solver::~Solver() = default;
Solver::Solver(Solver&&) noexcept = default;
Solver& Solver::operator=(Solver&&) noexcept = default;

Expr Solver::bool_var(const std::string& name) {
    return Expr::Impl::make(m_impl->holder, m_impl->holder->ctx.bool_const(name.c_str()));
}

Expr Solver::int_var(const std::string& name) {
    return Expr::Impl::make(m_impl->holder, m_impl->holder->ctx.int_const(name.c_str()));
}

Expr Solver::real_var(const std::string& name) {
    return Expr::Impl::make(m_impl->holder, m_impl->holder->ctx.real_const(name.c_str()));
}

Expr Solver::bv_var(const std::string& name, unsigned bits) {
    return Expr::Impl::make(m_impl->holder, m_impl->holder->ctx.bv_const(name.c_str(), bits));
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

std::string Solver::model_string() const {
    if (!m_impl->last_model.has_value()) {
        return {};
    }
    std::ostringstream oss;
    oss << *m_impl->last_model;
    return oss.str();
}

} // namespace viz::smt
