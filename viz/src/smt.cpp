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

        z3::expr real_const_for(z3::context &ctx, double v) {
            std::ostringstream oss;
            oss << std::setprecision(17) << v;
            return ctx.real_val(oss.str().c_str());
        }

    } // namespace

    struct Expr::Impl {
        std::shared_ptr<ContextHolder> holder;
        z3::expr expr;

        Impl(std::shared_ptr<ContextHolder> h, z3::expr e) : holder(std::move(h)), expr(std::move(e)) {}

        static Expr make(std::shared_ptr<ContextHolder> h, z3::expr e) { return Expr(std::make_shared<Impl>(std::move(h), std::move(e))); }

        static const z3::expr &unwrap(const Expr &e) { return e.m_impl->expr; }

        static const std::shared_ptr<ContextHolder> &ctx_holder(const Expr &e) { return e.m_impl->holder; }

        static z3::expr_vector to_vec(const std::vector<Expr> &exprs, const char *fn_name) {
            if (exprs.empty()) {
                throw std::invalid_argument(std::string(fn_name) + ": empty expression list");
            }
            z3::expr_vector vec(exprs.front().m_impl->holder->ctx);
            for (const Expr &e : exprs) {
                vec.push_back(e.m_impl->expr);
            }
            return vec;
        }
    };

    Expr::Expr(std::shared_ptr<Impl> impl) : m_impl(std::move(impl)) {}

    Expr operator-(const Expr &a) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), -Expr::Impl::unwrap(a)); }

    Expr operator!(const Expr &a) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), !Expr::Impl::unwrap(a)); }

    Expr operator+(const Expr &a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) + Expr::Impl::unwrap(b)); }
    Expr operator-(const Expr &a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) - Expr::Impl::unwrap(b)); }
    Expr operator*(const Expr &a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) * Expr::Impl::unwrap(b)); }
    Expr operator/(const Expr &a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) / Expr::Impl::unwrap(b)); }

    Expr operator+(const Expr &a, int b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) + b); }
    Expr operator+(int a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(b), a + Expr::Impl::unwrap(b)); }
    Expr operator-(const Expr &a, int b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) - b); }
    Expr operator-(int a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(b), a - Expr::Impl::unwrap(b)); }
    Expr operator*(const Expr &a, int b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) * b); }
    Expr operator*(int a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(b), a * Expr::Impl::unwrap(b)); }
    Expr operator/(const Expr &a, int b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) / b); }
    Expr operator/(int a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(b), a / Expr::Impl::unwrap(b)); }

    Expr operator+(const Expr &a, double b) {
        const auto &h = Expr::Impl::ctx_holder(a);
        return Expr::Impl::make(h, Expr::Impl::unwrap(a) + real_const_for(h->ctx, b));
    }
    Expr operator+(double a, const Expr &b) {
        const auto &h = Expr::Impl::ctx_holder(b);
        return Expr::Impl::make(h, real_const_for(h->ctx, a) + Expr::Impl::unwrap(b));
    }
    Expr operator-(const Expr &a, double b) {
        const auto &h = Expr::Impl::ctx_holder(a);
        return Expr::Impl::make(h, Expr::Impl::unwrap(a) - real_const_for(h->ctx, b));
    }
    Expr operator-(double a, const Expr &b) {
        const auto &h = Expr::Impl::ctx_holder(b);
        return Expr::Impl::make(h, real_const_for(h->ctx, a) - Expr::Impl::unwrap(b));
    }
    Expr operator*(const Expr &a, double b) {
        const auto &h = Expr::Impl::ctx_holder(a);
        return Expr::Impl::make(h, Expr::Impl::unwrap(a) * real_const_for(h->ctx, b));
    }
    Expr operator*(double a, const Expr &b) {
        const auto &h = Expr::Impl::ctx_holder(b);
        return Expr::Impl::make(h, real_const_for(h->ctx, a) * Expr::Impl::unwrap(b));
    }
    Expr operator/(const Expr &a, double b) {
        const auto &h = Expr::Impl::ctx_holder(a);
        return Expr::Impl::make(h, Expr::Impl::unwrap(a) / real_const_for(h->ctx, b));
    }
    Expr operator/(double a, const Expr &b) {
        const auto &h = Expr::Impl::ctx_holder(b);
        return Expr::Impl::make(h, real_const_for(h->ctx, a) / Expr::Impl::unwrap(b));
    }

    Expr operator==(const Expr &a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) == Expr::Impl::unwrap(b)); }
    Expr operator!=(const Expr &a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) != Expr::Impl::unwrap(b)); }
    Expr operator<(const Expr &a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) < Expr::Impl::unwrap(b)); }
    Expr operator<=(const Expr &a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) <= Expr::Impl::unwrap(b)); }
    Expr operator>(const Expr &a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) > Expr::Impl::unwrap(b)); }
    Expr operator>=(const Expr &a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) >= Expr::Impl::unwrap(b)); }

    Expr operator==(const Expr &a, int b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) == b); }
    Expr operator==(int a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(b), a == Expr::Impl::unwrap(b)); }
    Expr operator!=(const Expr &a, int b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) != b); }
    Expr operator!=(int a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(b), a != Expr::Impl::unwrap(b)); }
    Expr operator<(const Expr &a, int b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) < b); }
    Expr operator<(int a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(b), a < Expr::Impl::unwrap(b)); }
    Expr operator<=(const Expr &a, int b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) <= b); }
    Expr operator<=(int a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(b), a <= Expr::Impl::unwrap(b)); }
    Expr operator>(const Expr &a, int b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) > b); }
    Expr operator>(int a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(b), a > Expr::Impl::unwrap(b)); }
    Expr operator>=(const Expr &a, int b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) >= b); }
    Expr operator>=(int a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(b), a >= Expr::Impl::unwrap(b)); }

    Expr operator==(const Expr &a, double b) {
        const auto &h = Expr::Impl::ctx_holder(a);
        return Expr::Impl::make(h, Expr::Impl::unwrap(a) == real_const_for(h->ctx, b));
    }
    Expr operator==(double a, const Expr &b) {
        const auto &h = Expr::Impl::ctx_holder(b);
        return Expr::Impl::make(h, real_const_for(h->ctx, a) == Expr::Impl::unwrap(b));
    }
    Expr operator!=(const Expr &a, double b) {
        const auto &h = Expr::Impl::ctx_holder(a);
        return Expr::Impl::make(h, Expr::Impl::unwrap(a) != real_const_for(h->ctx, b));
    }
    Expr operator!=(double a, const Expr &b) {
        const auto &h = Expr::Impl::ctx_holder(b);
        return Expr::Impl::make(h, real_const_for(h->ctx, a) != Expr::Impl::unwrap(b));
    }
    Expr operator<(const Expr &a, double b) {
        const auto &h = Expr::Impl::ctx_holder(a);
        return Expr::Impl::make(h, Expr::Impl::unwrap(a) < real_const_for(h->ctx, b));
    }
    Expr operator<(double a, const Expr &b) {
        const auto &h = Expr::Impl::ctx_holder(b);
        return Expr::Impl::make(h, real_const_for(h->ctx, a) < Expr::Impl::unwrap(b));
    }
    Expr operator<=(const Expr &a, double b) {
        const auto &h = Expr::Impl::ctx_holder(a);
        return Expr::Impl::make(h, Expr::Impl::unwrap(a) <= real_const_for(h->ctx, b));
    }
    Expr operator<=(double a, const Expr &b) {
        const auto &h = Expr::Impl::ctx_holder(b);
        return Expr::Impl::make(h, real_const_for(h->ctx, a) <= Expr::Impl::unwrap(b));
    }
    Expr operator>(const Expr &a, double b) {
        const auto &h = Expr::Impl::ctx_holder(a);
        return Expr::Impl::make(h, Expr::Impl::unwrap(a) > real_const_for(h->ctx, b));
    }
    Expr operator>(double a, const Expr &b) {
        const auto &h = Expr::Impl::ctx_holder(b);
        return Expr::Impl::make(h, real_const_for(h->ctx, a) > Expr::Impl::unwrap(b));
    }
    Expr operator>=(const Expr &a, double b) {
        const auto &h = Expr::Impl::ctx_holder(a);
        return Expr::Impl::make(h, Expr::Impl::unwrap(a) >= real_const_for(h->ctx, b));
    }
    Expr operator>=(double a, const Expr &b) {
        const auto &h = Expr::Impl::ctx_holder(b);
        return Expr::Impl::make(h, real_const_for(h->ctx, a) >= Expr::Impl::unwrap(b));
    }

    Expr operator&&(const Expr &a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) && Expr::Impl::unwrap(b)); }
    Expr operator||(const Expr &a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), Expr::Impl::unwrap(a) || Expr::Impl::unwrap(b)); }

    Expr implies(const Expr &a, const Expr &b) { return Expr::Impl::make(Expr::Impl::ctx_holder(a), z3::implies(Expr::Impl::unwrap(a), Expr::Impl::unwrap(b))); }

    Expr ite(const Expr &cond, const Expr &then_e, const Expr &else_e) {
        return Expr::Impl::make(Expr::Impl::ctx_holder(cond), z3::ite(Expr::Impl::unwrap(cond), Expr::Impl::unwrap(then_e), Expr::Impl::unwrap(else_e)));
    }

    Expr distinct(const std::vector<Expr> &exprs) {
        z3::expr_vector vec = Expr::Impl::to_vec(exprs, "distinct");
        return Expr::Impl::make(Expr::Impl::ctx_holder(exprs.front()), z3::distinct(vec));
    }

    Expr all_of(const std::vector<Expr> &exprs) {
        z3::expr_vector vec = Expr::Impl::to_vec(exprs, "all_of");
        return Expr::Impl::make(Expr::Impl::ctx_holder(exprs.front()), z3::mk_and(vec));
    }

    Expr any_of(const std::vector<Expr> &exprs) {
        z3::expr_vector vec = Expr::Impl::to_vec(exprs, "any_of");
        return Expr::Impl::make(Expr::Impl::ctx_holder(exprs.front()), z3::mk_or(vec));
    }

    Expr at_least_one(const std::vector<Expr> &exprs) { return any_of(exprs); }

    Expr at_most_one(const std::vector<Expr> &exprs) {
        z3::expr_vector vec = Expr::Impl::to_vec(exprs, "at_most_one");
        return Expr::Impl::make(Expr::Impl::ctx_holder(exprs.front()), z3::atmost(vec, 1));
    }

    Expr exactly_one(const std::vector<Expr> &exprs) { return at_least_one(exprs) && at_most_one(exprs); }

    Expr sum(const std::vector<Expr> &exprs) {
        z3::expr_vector vec = Expr::Impl::to_vec(exprs, "sum");
        return Expr::Impl::make(Expr::Impl::ctx_holder(exprs.front()), z3::sum(vec));
    }

    struct Solver::Impl {
        std::shared_ptr<ContextHolder> holder;
        z3::solver solver;
        std::optional<z3::model> last_model;

        Impl() : holder(std::make_shared<ContextHolder>()), solver(holder->ctx) {}
    };

    Solver::Solver() : m_impl(std::make_unique<Impl>()) {}

    Solver::~Solver() = default;
    Solver::Solver(Solver &&) noexcept = default;
    Solver &Solver::operator=(Solver &&) noexcept = default;

    Expr Solver::bool_var(const std::string &name) { return Expr::Impl::make(m_impl->holder, m_impl->holder->ctx.bool_const(name.c_str())); }

    Expr Solver::int_var(const std::string &name) { return Expr::Impl::make(m_impl->holder, m_impl->holder->ctx.int_const(name.c_str())); }

    Expr Solver::real_var(const std::string &name) { return Expr::Impl::make(m_impl->holder, m_impl->holder->ctx.real_const(name.c_str())); }

    Expr Solver::bv_var(const std::string &name, unsigned bits) { return Expr::Impl::make(m_impl->holder, m_impl->holder->ctx.bv_const(name.c_str(), bits)); }

    Expr Solver::bool_val(bool v) { return Expr::Impl::make(m_impl->holder, m_impl->holder->ctx.bool_val(v)); }

    Expr Solver::int_val(std::int64_t v) { return Expr::Impl::make(m_impl->holder, m_impl->holder->ctx.int_val(std::to_string(v).c_str())); }

    Expr Solver::real_val(double v) { return Expr::Impl::make(m_impl->holder, real_const_for(m_impl->holder->ctx, v)); }

    Expr Solver::bv_val(std::uint64_t v, unsigned bits) { return Expr::Impl::make(m_impl->holder, m_impl->holder->ctx.bv_val(std::to_string(v).c_str(), bits)); }

    void Solver::add(const Expr &constraint) { m_impl->solver.add(Expr::Impl::unwrap(constraint)); }

    void Solver::push() { m_impl->solver.push(); }

    void Solver::pop() {
        m_impl->solver.pop();
        m_impl->last_model.reset();
    }

    void Solver::reset() {
        m_impl->solver.reset();
        m_impl->last_model.reset();
    }

    Status Solver::solve() {
        const z3::check_result res = m_impl->solver.check();
        if (res == z3::sat) {
            m_impl->last_model.emplace(m_impl->solver.get_model());
            return Status::Sat;
        }
        m_impl->last_model.reset();
        return (res == z3::unsat) ? Status::Unsat : Status::Unknown;
    }

    Status Solver::solve(const std::vector<Expr> &assumptions) {
        z3::expr_vector vec(m_impl->holder->ctx);
        for (const Expr &a : assumptions) {
            vec.push_back(Expr::Impl::unwrap(a));
        }
        const z3::check_result res = m_impl->solver.check(vec);
        if (res == z3::sat) {
            m_impl->last_model.emplace(m_impl->solver.get_model());
            return Status::Sat;
        }
        m_impl->last_model.reset();
        return (res == z3::unsat) ? Status::Unsat : Status::Unknown;
    }

    bool Solver::get_bool(const Expr &e) const {
        if (!m_impl->last_model.has_value()) {
            throw std::runtime_error("Solver::get_bool called without a SAT model");
        }
        const z3::expr val = m_impl->last_model->eval(Expr::Impl::unwrap(e), true);
        return val.is_true();
    }

    std::int64_t Solver::get_int(const Expr &e) const {
        if (!m_impl->last_model.has_value()) {
            throw std::runtime_error("Solver::get_int called without a SAT model");
        }
        const z3::expr val = m_impl->last_model->eval(Expr::Impl::unwrap(e), true);
        return val.get_numeral_int64();
    }

    double Solver::get_real(const Expr &e) const {
        if (!m_impl->last_model.has_value()) {
            throw std::runtime_error("Solver::get_real called without a SAT model");
        }
        const z3::expr val = m_impl->last_model->eval(Expr::Impl::unwrap(e), true);
        return Z3_get_numeral_double(m_impl->holder->ctx, val);
    }

    std::uint64_t Solver::get_bv(const Expr &e) const {
        if (!m_impl->last_model.has_value()) {
            throw std::runtime_error("Solver::get_bv called without a SAT model");
        }
        const z3::expr val = m_impl->last_model->eval(Expr::Impl::unwrap(e), true);
        return val.get_numeral_uint64();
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
