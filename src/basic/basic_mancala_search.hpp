#pragma once

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <vector>

namespace mancala {

using StoneCount = std::uint32_t;

enum class EndRule { no_move_loses, empty_own_pits_wins };

struct Options {
  std::size_t pits;
  StoneCount stones;
  EndRule end_rule = EndRule::no_move_loses;
};

// The first half contains the mover's pits and the second half the opponent's.
using State = std::vector<StoneCount>;

struct StateHash {
  std::uint64_t operator()(const State &state) const noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const StoneCount stones : state) {
      hash = (hash ^ stones) * 1099511628211ULL;
    }
    return hash;
  }
};

using StateSet = std::unordered_set<State, StateHash>;

inline StoneCount positive_integer(std::string_view text) {
  StoneCount value = 0;
  const auto end = text.data() + text.size();
  const auto [ptr, error] = std::from_chars(text.data(), end, value);
  if (error != std::errc{} || ptr != end || value == 0) {
    throw std::invalid_argument("M and N must be positive integers");
  }
  return value;
}

inline Options parse_board(int argc, char *argv[]) {
  if (argc < 3) {
    throw std::invalid_argument("Specify M and N");
  }
  const StoneCount pits = positive_integer(argv[1]);
  const StoneCount stones = positive_integer(argv[2]);
  const std::uint64_t pit_count = 2ULL * pits;
  if (pit_count > std::numeric_limits<StoneCount>::max() / stones ||
      pit_count + 2 > std::vector<StoneCount>{}.max_size()) {
    throw std::invalid_argument(
        "Board dimensions or total stone count exceed supported limits");
  }

  return Options{pits, stones};
}

inline EndRule parse_end_rule(std::string_view flag, std::string_view value) {
  if (flag == "--end-rule" && value == "no_move_loses") {
    return EndRule::no_move_loses;
  }
  if (flag == "--end-rule" && value == "empty_own_pits_wins") {
    return EndRule::empty_own_pits_wins;
  }
  throw std::invalid_argument("Invalid option or value for " + std::string(flag));
}

inline std::size_t sow(std::vector<StoneCount> &cells, std::size_t selected) {
  const std::size_t cell_count = cells.size();
  const StoneCount picked = cells[selected];
  cells[selected] = 0;

  // Each complete lap adds one stone to every cell, including the starting pit.
  const auto laps = static_cast<StoneCount>(picked / cell_count);
  if (laps != 0) {
    for (auto &cell : cells) {
      cell += laps;
    }
  }
  std::size_t landing = selected;
  for (std::size_t remaining = picked % cell_count; remaining != 0;
       --remaining) {
    if (++landing == cell_count) {
      landing = 0;
    }
    ++cells[landing];
  }
  return landing;
}

class SuccessorGenerator {
 public:
  explicit SuccessorGenerator(std::size_t pits)
      : pits_(pits), side_width_(pits + 1), board_(2 * side_width_, 0),
        sown_(board_.size()), candidate_(2 * pits) {}

  template <typename Emit>
  bool expand(const State &state, EndRule end_rule, Emit emit) {
    // Stores are part of the sowing ring. Only the pits persist in the key.
    std::copy_n(state.begin(), pits_, board_.begin());
    std::copy_n(state.begin() + pits_, pits_, board_.begin() + side_width_);
    bool has_legal_move = false;
    for (std::size_t pit = 0; pit < pits_; ++pit) {
      if (board_[pit] == 0) {
        continue;
      }
      has_legal_move = true;
      sown_ = board_;
      const std::size_t landing = sow(sown_, pit);
      const bool wins =
          end_rule == EndRule::empty_own_pits_wins &&
          std::all_of(sown_.begin(), sown_.begin() + pits_,
                      [](StoneCount count) { return count == 0; });
      const bool extra_turn = !wins && landing == pits_;
      // On handoff, put the new mover's pits first. For an immediate win,
      // leave the empty pits first so the terminal state has no legal moves.
      const bool handoff = !wins && !extra_turn;
      const auto own = sown_.begin();
      const auto opponent = own + side_width_;
      std::copy_n(handoff ? opponent : own, pits_, candidate_.begin());
      std::copy_n(handoff ? own : opponent, pits_, candidate_.begin() + pits_);
      emit(candidate_, extra_turn);
    }
    return has_legal_move;
  }

 private:
  std::size_t pits_;
  std::size_t side_width_;
  State board_;
  State sown_;
  State candidate_;
};

} // namespace mancala
