#include <algorithm>
#include <catch2/catch_test_macros.hpp>

#include "car/tokenizer.hpp"

using namespace car;

TEST_CASE("same text produces same tokens", "[tokenizer]") {
  WordHashTokenizer tok;
  CHECK(tok.Encode("hello world") == tok.Encode("hello world"));
}

TEST_CASE("different text produces different tokens", "[tokenizer]") {
  WordHashTokenizer tok;
  CHECK(tok.Encode("hello world") != tok.Encode("goodbye world"));
}

TEST_CASE("shared prefix words produce shared token prefix", "[tokenizer]") {
  WordHashTokenizer tok;
  auto a = tok.Encode("the quick brown fox");
  auto b = tok.Encode("the quick brown fox jumps");

  REQUIRE(b.size() > a.size());
  CHECK(std::equal(a.begin(), a.end(), b.begin()));
}

TEST_CASE("empty text yields empty tokens", "[tokenizer]") {
  WordHashTokenizer tok;
  CHECK(tok.Encode("").empty());
}
