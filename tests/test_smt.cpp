#include "test_harness.hpp"
#include <viz/smt.hpp>

TEST(SmtNQueens8) {
    viz::smt::Solver s;
    std::vector<viz::smt::Expr> q;
    for (int c = 0; c < 8; ++c) {
        auto row = s.int_var("q" + std::to_string(c));
        s.add(row >= 0 && row < 8);
        q.push_back(row);
    }
    s.add(viz::smt::distinct(q));
    for (int i = 0; i < 8; ++i) {
        for (int j = i + 1; j < 8; ++j) {
            const int dc = j - i;
            s.add(q[static_cast<std::size_t>(i)] - q[static_cast<std::size_t>(j)] != dc);
            s.add(q[static_cast<std::size_t>(j)] - q[static_cast<std::size_t>(i)] != dc);
        }
    }
    CHECK_EQ(s.solve(), viz::smt::Status::Sat);

    std::vector<int> rows(8);
    for (std::size_t c = 0; c < 8; ++c) {
        rows[c] = static_cast<int>(s.get_int(q[c]));
    }
    for (std::size_t i = 0; i < 8; ++i) {
        CHECK(rows[i] >= 0 && rows[i] < 8);
        for (std::size_t j = i + 1; j < 8; ++j) {
            const int dc = static_cast<int>(j - i);
            CHECK(rows[i] != rows[j]);
            CHECK(rows[i] - rows[j] != dc);
            CHECK(rows[j] - rows[i] != dc);
        }
    }
}

TEST(SmtUnsatPinnedNQueens) {
    viz::smt::Solver s;
    std::vector<viz::smt::Expr> q;
    for (int c = 0; c < 4; ++c) {
        auto row = s.int_var("q" + std::to_string(c));
        s.add(row >= 0 && row < 4);
        q.push_back(row);
    }
    s.add(viz::smt::distinct(q));
    s.add(q[0] == 1);
    s.add(q[2] == 1);
    CHECK_EQ(s.solve(), viz::smt::Status::Unsat);
}

TEST(SmtTimeout) {
    viz::smt::Solver s;
    s.set_timeout(50);

    constexpr int N = 40;
    std::vector<viz::smt::Expr> p;
    p.reserve(N);
    for (int i = 0; i < N; ++i) {
        auto v = s.int_var("p" + std::to_string(i));
        s.add(v >= 0 && v < N - 1);
        p.push_back(v);
    }
    s.add(viz::smt::distinct(p));

    const auto st = s.solve();
    CHECK(st == viz::smt::Status::Unknown || st == viz::smt::Status::Unsat);
}

TEST(SmtSortErrorReturnsError) {
    viz::smt::Solver s;
    auto x = s.int_var("x");
    auto b = s.bool_var("b");
    s.add(x == b);
    CHECK_EQ(s.solve(), viz::smt::Status::Error);
    CHECK(!s.last_error().empty());
}

TEST(SmtNonBoolAddAndPushPopError) {
    viz::smt::Solver s;
    auto x = s.int_var("x");
    s.push();
    s.add(x + 1); // Int sort, not Bool
    CHECK_EQ(s.solve(), viz::smt::Status::Error);
    CHECK(!s.last_error().empty());

    s.pop();
    s.add(x == 7);
    CHECK_EQ(s.solve(), viz::smt::Status::Sat);
    CHECK_EQ(s.get_int(x), 7);
}

TEST(SmtSimpleSum) {
    viz::smt::Solver s;
    auto x = s.int_var("x");
    auto y = s.int_var("y");
    s.add(x + y == 10);
    s.add(x - y == 2);
    CHECK_EQ(s.solve(), viz::smt::Status::Sat);
    CHECK_EQ(s.get_int(x), 6);
    CHECK_EQ(s.get_int(y), 4);
}

TEST(SmtDistinct) {
    viz::smt::Solver s;
    std::vector<viz::smt::Expr> xs;
    for (int i = 0; i < 3; ++i) {
        auto v = s.int_var("v" + std::to_string(i));
        s.add(v >= 0 && v < 3);
        xs.push_back(v);
    }
    s.add(viz::smt::distinct(xs));
    CHECK_EQ(s.solve(), viz::smt::Status::Sat);
    const int a = static_cast<int>(s.get_int(xs[0]));
    const int b = static_cast<int>(s.get_int(xs[1]));
    const int c = static_cast<int>(s.get_int(xs[2]));
    CHECK(a != b);
    CHECK(b != c);
    CHECK(a != c);
}

TEST(SmtAtMostOne) {
    viz::smt::Solver s;
    std::vector<viz::smt::Expr> bs;
    for (int i = 0; i < 4; ++i) {
        bs.push_back(s.bool_var("b" + std::to_string(i)));
    }
    s.add(viz::smt::at_most_one(bs));
    s.add(bs[0] && bs[2]);
    CHECK_EQ(s.solve(), viz::smt::Status::Unsat);
}
