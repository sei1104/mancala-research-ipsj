#pragma once

#include "kalah_rules.hpp"

#include <numeric>

namespace kalah {

class DenseStateCodec {
public:
  using Key = std::uint64_t;

  static Key table_size(const Setup &setup) {
    const Key stones = 2ULL * setup.pits * setup.stones;
    const Key explicit_cells = 2ULL * setup.pits + 1;
    const Key top = stones + explicit_cells;
    const Key terms = std::min(stones, explicit_cells);
    Key layouts = 1;
    for (Key i = 1; i <= terms; ++i) {
      // Cancel the denominator before multiplication to avoid overflow.
      const Key factor = top - i + 1;
      const Key common = std::gcd(factor, i);
      layouts /= i / common;
      if (layouts > std::numeric_limits<Key>::max() / turn_count / (factor / common)) {
        throw std::invalid_argument("Dense table exceeds 64-bit IDs. Use --visited sparse.");
      }
      layouts *= factor / common;
    }
    return layouts * turn_count;
  }

  // Construct only after table_size has confirmed the space fits in Key.
  explicit DenseStateCodec(const Setup &setup)
      : total_stones_(2ULL * setup.pits * setup.stones),
        explicit_cells_(2ULL * setup.pits + 1),
        binomial_(total_stones_ + explicit_cells_ + 1,
                  std::vector<Key>(explicit_cells_ + 1)) {
    for (std::size_t n = 0; n < binomial_.size(); ++n) {
      binomial_[n][0] = 1;
      for (std::size_t k = 1; k <= std::min(n, explicit_cells_); ++k) {
        // Only unused coefficients can exceed the validated layout count.
        const Key left = binomial_[n - 1][k - 1];
        const Key right = binomial_[n - 1][k];
        constexpr Key limit = std::numeric_limits<Key>::max();
        binomial_[n][k] = left > limit - right ? limit : left + right;
      }
    }
  }

  void encode(const State &state, Key &key) const {
    Key layout = 0;
    std::size_t remaining = total_stones_;
    for (std::size_t i = 0; i < explicit_cells_; ++i) {
      const std::size_t parts = explicit_cells_ - i;
      const auto stones = state.cells[i];
      layout += suffix_count(remaining, parts) -
                suffix_count(remaining - stones, parts);
      remaining -= stones;
    }
    key = layout * turn_count + static_cast<Key>(state.turn);
  }

  void decode(Key key, State &state) const {
    state.turn = static_cast<Turn>(key % turn_count);
    Key layout = key / turn_count;
    std::size_t remaining = total_stones_;
    for (std::size_t i = 0; i < explicit_cells_; ++i) {
      const std::size_t parts = explicit_cells_ - i;
      const Key all = suffix_count(remaining, parts);
      std::size_t lower = 0;
      std::size_t upper = remaining + 1;
      while (upper - lower > 1) {
        const std::size_t middle = lower + (upper - lower) / 2;
        if (all - suffix_count(remaining - middle, parts) <= layout) {
          lower = middle;
        } else {
          upper = middle;
        }
      }
      layout -= all - suffix_count(remaining - lower, parts);
      state.cells[i] = static_cast<StoneCount>(lower);
      remaining -= lower;
    }
    state.cells.back() = static_cast<StoneCount>(remaining);
  }

private:
  static constexpr Key turn_count = 3;

  Key suffix_count(std::size_t remaining, std::size_t parts) const {
    // The north store is the residual part after the explicit cells.
    return binomial_[remaining + parts][parts];
  }

  std::size_t total_stones_;
  std::size_t explicit_cells_;
  std::vector<std::vector<Key>> binomial_;
};

} // namespace kalah
