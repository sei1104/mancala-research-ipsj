#pragma once

#include "mancala_basic_search.hpp"

#include <numeric>

namespace mancala {

class DenseStateCodec {
public:
  using Key = std::uint64_t;

  explicit DenseStateCodec(const Options &options)
      : pits_(options.pits), total_stones_(2 * pits_ * options.stones) {
    // Check C(S + P, P) before allocating the ranking table.
    Key count = 1;
    for (Key p = 1; p <= 2 * pits_; ++p) {
      const Key factor = total_stones_ + p;
      const Key common = std::gcd(factor, p);
      count /= p / common;
      if (count > std::numeric_limits<Key>::max() / (factor / common)) {
        throw std::invalid_argument("Dense table exceeds 64-bit IDs. Use --visited sparse.");
      }
      count *= factor / common;
    }

    // Each entry C(s + p, p) is bounded by the full state count.
    counts_.assign((total_stones_ + 1) * (2 * pits_ + 1), 1);
    for (std::size_t p = 1; p <= 2 * pits_; ++p) {
      for (std::size_t s = 1; s <= total_stones_; ++s) {
        counts_[p * (total_stones_ + 1) + s] =
            suffix_count(s - 1, p) + suffix_count(s, p - 1);
      }
    }
  }

  Key state_space_size() const { return suffix_count(total_stones_, 2 * pits_); }

  Key initial(StoneCount stones) const {
    std::vector<StoneCount> side(pits_, stones);
    Key key = 0;
    encode(side.data(), side.data(), key);
    return key;
  }

  void encode(const StoneCount *own, const StoneCount *opponent, Key &key) const {
    key = 0;
    std::size_t remaining = total_stones_;
    std::size_t parts = 2 * pits_;
    for (const StoneCount *side : {own, opponent}) {
      for (std::size_t pit = 0; pit < pits_; ++pit) {
        // Count all suffixes with a smaller value at the current pit.
        const auto stones = side[pit];
        key += suffix_count(remaining, parts) -
               suffix_count(remaining - stones, parts);
        remaining -= stones;
        --parts;
      }
    }
  }

  void decode(Key key, StoneCount *own, StoneCount *opponent) const {
    std::size_t remaining = total_stones_;
    std::size_t parts = 2 * pits_;
    for (StoneCount *side : {own, opponent}) {
      for (std::size_t pit = 0; pit < pits_; ++pit) {
        const Key all = suffix_count(remaining, parts);
        std::size_t lower = 0;
        std::size_t upper = remaining + 1;
        while (upper - lower > 1) {
          const auto middle = lower + (upper - lower) / 2;
          if (all - suffix_count(remaining - middle, parts) <= key) {
            lower = middle;
          } else {
            upper = middle;
          }
        }
        key -= all - suffix_count(remaining - lower, parts);
        side[pit] = static_cast<StoneCount>(lower);
        remaining -= lower;
        --parts;
      }
    }
  }

private:
  Key suffix_count(std::size_t remaining, std::size_t parts) const {
    return counts_[parts * (total_stones_ + 1) + remaining];
  }

  std::vector<Key> counts_;
  std::size_t pits_;
  std::size_t total_stones_;
};

} // namespace mancala
