#pragma once

#include <string>
#include <vector>

#include "car/prefix_trie.hpp"

namespace car {

// Turns prompt text into a token sequence for prefix matching. This
// only needs to be *consistent* (same text -> same tokens every time)
// and reasonably fine-grained — it does not need to match vLLM's own
// tokenizer, since the trie is a router-side affinity hint, not a
// ground-truth cache index.
class Tokenizer {
 public:
  virtual ~Tokenizer() = default;
  virtual std::vector<TokenId> Encode(const std::string& text) const = 0;
};

// Whitespace/word-boundary tokenizer: hashes each word to a stable
// TokenId. Good enough for prefix-matching purposes and has zero
// external dependencies. Swap in a real BPE tokenizer (e.g. via
// tiktoken or HF tokenizers bindings) if exact vLLM-token alignment
// is ever needed.
class WordHashTokenizer : public Tokenizer {
 public:
  std::vector<TokenId> Encode(const std::string& text) const override;
};

}  // namespace car
