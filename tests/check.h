#pragma once

#include <cstdlib>
#include <iostream>

template <typename A, typename B>
void expectEqual(const A& actual, const B& expected, const char* what, int line) {
  if (actual == expected) return;
  std::cerr << "line " << line << ": " << what << "\n  got:      [" << actual << "]\n  expected: [" << expected << "]\n";
  std::exit(1);
}

#define EXPECT_EQ(actual, expected) expectEqual((actual), (expected), #actual, __LINE__)
