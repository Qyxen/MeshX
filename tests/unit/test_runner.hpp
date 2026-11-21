// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#ifdef CAD2DAGMC_USE_CATCH2
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#define C2D_TEST(name) TEST_CASE(name)
#define C2D_CHECK(expr) CHECK(expr)
#define C2D_REQUIRE(expr) REQUIRE(expr)
#define C2D_APPROX(a, b, tol) CHECK(std::abs((a) - (b)) <= (tol))
#else
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace cad2dagmc_test {

struct Case {
  std::string name;
  std::function<void()> fn;
};

inline std::vector<Case>& registry() {
  static std::vector<Case> cases;
  return cases;
}

inline int& failures() {
  static int count = 0;
  return count;
}

struct Registrar {
  Registrar(const char* name, std::function<void()> fn) {
    registry().push_back({name, std::move(fn)});
  }
};

}  // namespace cad2dagmc_test

#define C2D_CONCAT_IMPL(a, b) a##b
#define C2D_CONCAT(a, b) C2D_CONCAT_IMPL(a, b)
#define C2D_TEST(name)                                                         \
  static void C2D_CONCAT(c2d_test_fn_, __LINE__)();                            \
  static cad2dagmc_test::Registrar C2D_CONCAT(c2d_reg_, __LINE__)(             \
      name, C2D_CONCAT(c2d_test_fn_, __LINE__));                               \
  static void C2D_CONCAT(c2d_test_fn_, __LINE__)()

#define C2D_CHECK(expr)                                                        \
  do {                                                                         \
    if (!(expr)) {                                                             \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);     \
      ++cad2dagmc_test::failures();                                            \
    }                                                                          \
  } while (false)

#define C2D_REQUIRE(expr)                                                      \
  do {                                                                         \
    if (!(expr)) {                                                             \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);     \
      ++cad2dagmc_test::failures();                                            \
      return;                                                                  \
    }                                                                          \
  } while (false)

#define C2D_APPROX(a, b, tol) C2D_CHECK(std::abs((a) - (b)) <= (tol))

int main() {
  for (const auto& c : cad2dagmc_test::registry()) {
    c.fn();
  }
  if (cad2dagmc_test::failures() > 0) {
    std::fprintf(stderr, "%d check(s) failed.\n", cad2dagmc_test::failures());
    return 1;
  }
  std::printf("All %zu test case(s) passed.\n", cad2dagmc_test::registry().size());
  return 0;
}
#endif
