#include "car/tokenizer.hpp"

#include <functional>
#include <sstream>

namespace car {

std::vector<TokenId> WordHashTokenizer::Encode(const std::string& text) const {
  std::vector<TokenId> tokens;
  std::istringstream stream(text);
  std::string word;
  std::hash<std::string> hasher;
  while (stream >> word) {
    tokens.push_back(static_cast<TokenId>(hasher(word) & 0x7fffffff));
  }
  return tokens;
}

}  // namespace car
