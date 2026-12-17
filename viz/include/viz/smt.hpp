#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace viz::smt {

    enum class Status { Sat, Unsat, Unknown };

    class Solver;

    class Expr {
    public:
        Expr(const Expr &) = default;
        Expr &operator=(const Expr &) = default;
        Expr(Expr &&) noexcept = default;
        Expr &operator=(Expr &&) noexcept = default;
        ~Expr() = default;

    private:
        friend class Solver;
        struct Impl;
        std::shared_ptr<Impl> m_impl;

        explicit Expr(std::shared_ptr<Impl> impl);

        friend Expr operator-(const Expr &a);
        friend Expr operator!(const Expr &a);

        friend Expr operator+(const Expr &a, const Expr &b);
        friend Expr operator-(const Expr &a, const Expr &b);
        friend Expr operator*(const Expr &a, const Expr &b);
        friend Expr operator/(const Expr &a, const Expr &b);

        friend Expr operator+(const Expr &a, int b);
        friend Expr operator+(int a, const Expr &b);
        friend Expr operator-(const Expr &a, int b);
        friend Expr operator-(int a, const Expr &b);
        friend Expr operator*(const Expr &a, int b);
        friend Expr operator*(int a, const Expr &b);
        friend Expr operator/(const Expr &a, int b);
        friend Expr operator/(int a, const Expr &b);

        friend Expr operator+(const Expr &a, double b);
        friend Expr operator+(double a, const Expr &b);
        friend Expr operator-(const Expr &a, double b);
        friend Expr operator-(double a, const Expr &b);
        friend Expr operator*(const Expr &a, double b);
        friend Expr operator*(double a, const Expr &b);
        friend Expr operator/(const Expr &a, double b);
        friend Expr operator/(double a, const Expr &b);

        friend Expr operator==(const Expr &a, const Expr &b);
        friend Expr operator!=(const Expr &a, const Expr &b);
        friend Expr operator<(const Expr &a, const Expr &b);
        friend Expr operator<=(const Expr &a, const Expr &b);
        friend Expr operator>(const Expr &a, const Expr &b);
        friend Expr operator>=(const Expr &a, const Expr &b);

        friend Expr operator==(const Expr &a, int b);
        friend Expr operator==(int a, const Expr &b);
        friend Expr operator!=(const Expr &a, int b);
        friend Expr operator!=(int a, const Expr &b);
        friend Expr operator<(const Expr &a, int b);
        friend Expr operator<(int a, const Expr &b);
        friend Expr operator<=(const Expr &a, int b);
        friend Expr operator<=(int a, const Expr &b);
        friend Expr operator>(const Expr &a, int b);
        friend Expr operator>(int a, const Expr &b);
        friend Expr operator>=(const Expr &a, int b);
        friend Expr operator>=(int a, const Expr &b);

        friend Expr operator==(const Expr &a, double b);
        friend Expr operator==(double a, const Expr &b);
        friend Expr operator!=(const Expr &a, double b);
        friend Expr operator!=(double a, const Expr &b);
        friend Expr operator<(const Expr &a, double b);
        friend Expr operator<(double a, const Expr &b);
        friend Expr operator<=(const Expr &a, double b);
        friend Expr operator<=(double a, const Expr &b);
        friend Expr operator>(const Expr &a, double b);
        friend Expr operator>(double a, const Expr &b);
        friend Expr operator>=(const Expr &a, double b);
        friend Expr operator>=(double a, const Expr &b);

        friend Expr operator&&(const Expr &a, const Expr &b);
        friend Expr operator||(const Expr &a, const Expr &b);

        friend Expr implies(const Expr &a, const Expr &b);
        friend Expr ite(const Expr &cond, const Expr &then_e, const Expr &else_e);
        friend Expr distinct(const std::vector<Expr> &exprs);
        friend Expr all_of(const std::vector<Expr> &exprs);
        friend Expr any_of(const std::vector<Expr> &exprs);
        friend Expr at_least_one(const std::vector<Expr> &exprs);
        friend Expr at_most_one(const std::vector<Expr> &exprs);
        friend Expr exactly_one(const std::vector<Expr> &exprs);
        friend Expr sum(const std::vector<Expr> &exprs);
    };

    Expr operator-(const Expr &a);
    Expr operator!(const Expr &a);

    Expr operator+(const Expr &a, const Expr &b);
    Expr operator-(const Expr &a, const Expr &b);
    Expr operator*(const Expr &a, const Expr &b);
    Expr operator/(const Expr &a, const Expr &b);

    Expr operator+(const Expr &a, int b);
    Expr operator+(int a, const Expr &b);
    Expr operator-(const Expr &a, int b);
    Expr operator-(int a, const Expr &b);
    Expr operator*(const Expr &a, int b);
    Expr operator*(int a, const Expr &b);
    Expr operator/(const Expr &a, int b);
    Expr operator/(int a, const Expr &b);

    Expr operator+(const Expr &a, double b);
    Expr operator+(double a, const Expr &b);
    Expr operator-(const Expr &a, double b);
    Expr operator-(double a, const Expr &b);
    Expr operator*(const Expr &a, double b);
    Expr operator*(double a, const Expr &b);
    Expr operator/(const Expr &a, double b);
    Expr operator/(double a, const Expr &b);

    Expr operator==(const Expr &a, const Expr &b);
    Expr operator!=(const Expr &a, const Expr &b);
    Expr operator<(const Expr &a, const Expr &b);
    Expr operator<=(const Expr &a, const Expr &b);
    Expr operator>(const Expr &a, const Expr &b);
    Expr operator>=(const Expr &a, const Expr &b);

    Expr operator==(const Expr &a, int b);
    Expr operator==(int a, const Expr &b);
    Expr operator!=(const Expr &a, int b);
    Expr operator!=(int a, const Expr &b);
    Expr operator<(const Expr &a, int b);
    Expr operator<(int a, const Expr &b);
    Expr operator<=(const Expr &a, int b);
    Expr operator<=(int a, const Expr &b);
    Expr operator>(const Expr &a, int b);
    Expr operator>(int a, const Expr &b);
    Expr operator>=(const Expr &a, int b);
    Expr operator>=(int a, const Expr &b);

    Expr operator==(const Expr &a, double b);
    Expr operator==(double a, const Expr &b);
    Expr operator!=(const Expr &a, double b);
    Expr operator!=(double a, const Expr &b);
    Expr operator<(const Expr &a, double b);
    Expr operator<(double a, const Expr &b);
    Expr operator<=(const Expr &a, double b);
    Expr operator<=(double a, const Expr &b);
    Expr operator>(const Expr &a, double b);
    Expr operator>(double a, const Expr &b);
    Expr operator>=(const Expr &a, double b);
    Expr operator>=(double a, const Expr &b);

    Expr operator&&(const Expr &a, const Expr &b);
    Expr operator||(const Expr &a, const Expr &b);

    Expr implies(const Expr &a, const Expr &b);
    Expr ite(const Expr &cond, const Expr &then_e, const Expr &else_e);
    Expr distinct(const std::vector<Expr> &exprs);
    Expr all_of(const std::vector<Expr> &exprs);
    Expr any_of(const std::vector<Expr> &exprs);
    Expr at_least_one(const std::vector<Expr> &exprs);
    Expr at_most_one(const std::vector<Expr> &exprs);
    Expr exactly_one(const std::vector<Expr> &exprs);
    Expr sum(const std::vector<Expr> &exprs);

    class Solver {
    public:
        Solver();
        ~Solver();

        Solver(const Solver &) = delete;
        Solver &operator=(const Solver &) = delete;
        Solver(Solver &&) noexcept;
        Solver &operator=(Solver &&) noexcept;

        Expr bool_var(const std::string &name);
        Expr int_var(const std::string &name);
        Expr real_var(const std::string &name);
        Expr bv_var(const std::string &name, unsigned bits);

        Expr bool_val(bool v);
        Expr int_val(std::int64_t v);
        Expr real_val(double v);
        Expr bv_val(std::uint64_t v, unsigned bits);

        void add(const Expr &constraint);
        void push();
        void pop();
        void reset();
        Status solve();
        Status solve(const std::vector<Expr> &assumptions);

        bool get_bool(const Expr &e) const;
        std::int64_t get_int(const Expr &e) const;
        double get_real(const Expr &e) const;
        std::uint64_t get_bv(const Expr &e) const;
        std::string model_string() const;

    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };

} // namespace viz::smt
