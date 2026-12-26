#pragma once

#include "mancala_basic_search.hpp"

#include <array>

namespace mancala {

class DenseStateCodec {
public:
  using Key = std::uint64_t;

  static bool supports(const Options &options) {
    return options.pits >= 2 && options.pits <= max_pits &&
           options.stones <= max_stones_per_pit;
  }

  explicit DenseStateCodec(const Options &options)
      : pits_(options.pits), total_stones_(2 * pits_ * options.stones) {}

  Key state_space_size() const { return suffix_count(total_stones_, 2 * pits_); }

  Key initial(StoneCount stones) const {
    std::array<StoneCount, max_pits> side;
    side.fill(stones);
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
  static constexpr std::size_t max_pits = 6;
  static constexpr std::size_t max_stones_per_pit = 4;
  static constexpr std::size_t max_parts = 2 * max_pits;
  static constexpr std::size_t max_total_stones = max_parts * max_stones_per_pit;

  static constexpr auto binomial = [] {
    std::array<std::array<Key, max_parts + 1>, max_total_stones + max_parts + 1>
        table{};
    for (std::size_t n = 0; n < table.size(); ++n) {
      table[n][0] = 1;
      for (std::size_t k = 1; k <= std::min(n, max_parts); ++k) {
        table[n][k] = table[n - 1][k - 1] + table[n - 1][k];
      }
    }
    return table;
  }();

  // A residual part accounts for stones in the stores.
  static Key suffix_count(std::size_t remaining, std::size_t parts) {
    return binomial[remaining + parts][parts];
  }

  std::size_t pits_;
  std::size_t total_stones_;
};

} // namespace mancala
