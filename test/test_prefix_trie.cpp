#include <catch2/catch_test_macros.hpp>
#include <thread>

#include "car/prefix_trie.hpp"

using namespace car;

TEST_CASE("empty trie has no match", "[prefix_trie]") {
  PrefixTrie trie;
  REQUIRE_FALSE(trie.LongestPrefixMatch({1, 2, 3}).has_value());
}

TEST_CASE("exact prefix match returns full length", "[prefix_trie]") {
  PrefixTrie trie;
  trie.Insert({1, 2, 3}, /*replica_id=*/7);

  auto match = trie.LongestPrefixMatch({1, 2, 3});
  REQUIRE(match.has_value());
  CHECK(match->replica_id == 7);
  CHECK(match->matched_tokens == 3);
}

TEST_CASE("longer query matches stored prefix", "[prefix_trie]") {
  PrefixTrie trie;
  trie.Insert({1, 2, 3}, /*replica_id=*/7);

  auto match = trie.LongestPrefixMatch({1, 2, 3, 4, 5});
  REQUIRE(match.has_value());
  CHECK(match->replica_id == 7);
  CHECK(match->matched_tokens == 3);
}

TEST_CASE("divergent query matches only common prefix", "[prefix_trie]") {
  PrefixTrie trie;
  trie.Insert({1, 2, 3}, /*replica_id=*/1);
  trie.Insert({1, 2, 9}, /*replica_id=*/2);

  auto match = trie.LongestPrefixMatch({1, 2, 3});
  REQUIRE(match.has_value());
  CHECK(match->replica_id == 1);
  CHECK(match->matched_tokens == 3);
}

TEST_CASE("no common prefix returns nullopt", "[prefix_trie]") {
  PrefixTrie trie;
  trie.Insert({1, 2, 3}, /*replica_id=*/1);

  REQUIRE_FALSE(trie.LongestPrefixMatch({9, 8, 7}).has_value());
}

TEST_CASE("longest prefix among nested entries wins", "[prefix_trie]") {
  PrefixTrie trie;
  trie.Insert({1, 2}, /*replica_id=*/1);
  trie.Insert({1, 2, 3, 4}, /*replica_id=*/2);

  auto match = trie.LongestPrefixMatch({1, 2, 3, 4, 5});
  REQUIRE(match.has_value());
  CHECK(match->replica_id == 2);
  CHECK(match->matched_tokens == 4);
}

TEST_CASE("evicting a replica clears its entries", "[prefix_trie]") {
  PrefixTrie trie;
  trie.Insert({1, 2, 3}, /*replica_id=*/1);
  trie.EvictReplica(1);

  REQUIRE_FALSE(trie.LongestPrefixMatch({1, 2, 3}).has_value());
}

TEST_CASE("expired entries are not matched", "[prefix_trie]") {
  PrefixTrie trie(std::chrono::milliseconds(10));
  trie.Insert({1, 2, 3}, /*replica_id=*/1);

  std::this_thread::sleep_for(std::chrono::milliseconds(30));

  REQUIRE_FALSE(trie.LongestPrefixMatch({1, 2, 3}).has_value());
}

TEST_CASE("sweep removes expired empty branches", "[prefix_trie]") {
  PrefixTrie trie(std::chrono::milliseconds(10));
  trie.Insert({1, 2, 3}, /*replica_id=*/1);
  std::this_thread::sleep_for(std::chrono::milliseconds(30));

  trie.SweepExpired();
  CHECK(trie.NodeCount() == 1);  // root only
}
