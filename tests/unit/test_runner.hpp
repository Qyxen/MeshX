// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#ifdef MESHX_USE_CATCH2
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#define MESHX_TEST(name) TEST_CASE(name)
#define MESHX_CHECK(expr) CHECK(expr)
#define MESHX_REQUIRE(expr) REQUIRE(expr)
#define MESHX_APPROX(a, b, tol) CHECK(std::abs((a) - (b)) <= (tol))
#else
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace meshx_test {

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

}  // namespace meshx_test

#define MESHX_CONCAT_IMPL(a, b) a##b
#define MESHX_CONCAT(a, b) MESHX_CONCAT_IMPL(a, b)
#define MESHX_TEST(name)                                                         \
  static void MESHX_CONCAT(meshx_test_fn_, __LINE__)();                            \
  static meshx_test::Registrar MESHX_CONCAT(meshx_reg_, __LINE__)(             \
      name, MESHX_CONCAT(meshx_test_fn_, __LINE__));                               \
  static void MESHX_CONCAT(meshx_test_fn_, __LINE__)()

#define MESHX_CHECK(expr)                                                        \
  do {                                                                         \
    if (!(expr)) {                                                             \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);     \
      ++meshx_test::failures();                                            \
    }                                                                          \
  } while (false)

#define MESHX_REQUIRE(expr)                                                      \
  do {                                                                         \
    if (!(expr)) {                                                             \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);     \
      ++meshx_test::failures();                                            \
      return;                                                                  \
    }                                                                          \
  } while (false)

#define MESHX_APPROX(a, b, tol) MESHX_CHECK(std::abs((a) - (b)) <= (tol))

int main() {
  for (const auto& c : meshx_test::registry()) {
    c.fn();
  }
  if (meshx_test::failures() > 0) {
    std::fprintf(stderr, "%d check(s) failed.\n", meshx_test::failures());
    return 1;
  }
  std::printf("All %zu test case(s) passed.\n", meshx_test::registry().size());
  return 0;
}
#endif
