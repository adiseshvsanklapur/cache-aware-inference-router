#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace car {

using ReplicaId = std::uint32_t;
using TokenId = std::int32_t;

// Result of a prefix lookup: which replica holds the longest cached
// prefix for a request, and how many tokens of that prefix matched.
struct PrefixMatch {
  ReplicaId replica_id{};
  std::size_t matched_tokens{0};
};

// A thread-safe trie over token sequences. Each node marks which
// replica(s) have generated a completion sharing that prefix, so the
// router can pick the replica whose vLLM instance most likely still
// holds the matching KV-cache blocks.
//
// This is a router-side *shadow* of each replica's cache state: we
// infer what's cached from routing history plus a TTL, we don't query
// vLLM directly. Nodes older than `ttl` are treated as stale and are
// lazily evicted on lookup/insert.
class PrefixTrie {
 public:
  explicit PrefixTrie(std::chrono::milliseconds ttl = std::chrono::minutes(5));

  // Records that `replica_id` now holds a completion covering
  // `tokens` as its prompt prefix (i.e. route the follow-up there).
  void Insert(const std::vector<TokenId>& tokens, ReplicaId replica_id);

  // Finds the replica holding the longest prefix of `tokens` that is
  // still within `ttl`. Returns nullopt on a total miss.
  std::optional<PrefixMatch> LongestPrefixMatch(
      const std::vector<TokenId>& tokens) const;

  // Removes all entries associated with a replica, e.g. on failure
  // or graceful removal from the fleet.
  void EvictReplica(ReplicaId replica_id);

  // Drops nodes whose last-touched time exceeds ttl. Called
  // periodically by a background sweep as well as lazily on lookup.
  std::size_t SweepExpired();

  std::size_t NodeCount() const;

 private:
  struct Node {
    std::unordered_map<TokenId, std::unique_ptr<Node>> children;
    std::optional<ReplicaId> replica_id;
    std::chrono::steady_clock::time_point last_touched;
  };

  bool IsExpired(const Node& node) const;

  mutable std::shared_mutex mutex_;
  std::unique_ptr<Node> root_;
  std::chrono::milliseconds ttl_;
};

}  // namespace car
