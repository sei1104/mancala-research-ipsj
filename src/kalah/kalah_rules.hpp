#pragma once

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <vector>

namespace kalah {

using StoneCount = std::uint32_t;
enum class Turn { south, north, finished };
enum class Winner { south, north, draw };

struct Setup {
  std::size_t pits;
  StoneCount stones;
};

struct State {
  // Fixed order: south pits, south store, north pits, north store.
  std::vector<StoneCount> cells;
  Turn turn;

  bool operator==(const State &other) const {
    return turn == other.turn && cells == other.cells;
  }
};

struct StateHash {
  std::size_t operator()(const State &state) const noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    for (StoneCount stones : state.cells) {
      hash = (hash ^ stones) * 1099511628211ULL;
    }
    hash = (hash ^ static_cast<unsigned>(state.turn)) * 1099511628211ULL;
    return static_cast<std::size_t>(hash);
  }
};

inline StoneCount positive_integer(std::string_view text) {
  StoneCount value = 0;
  const char *end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end || value == 0) {
    throw std::invalid_argument("M and N must be positive integers");
  }
  return value;
}

inline Setup parse_setup(int argc, char *argv[]) {
  if (argc != 3) {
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
  return {pits, stones};
}

inline State initial_state(const Setup &setup) {
  State state{std::vector<StoneCount>(2 * (setup.pits + 1), setup.stones),
              Turn::south};
  state.cells[setup.pits] = 0;
  state.cells.back() = 0;
  return state;
}

inline Winner winner(const State &terminal, std::size_t pits) {
  const StoneCount south = terminal.cells[pits];
  const StoneCount north = terminal.cells.back();
  if (south == north) {
    return Winner::draw;
  }
  return south > north ? Winner::south : Winner::north;
}

class SuccessorGenerator {
public:
  explicit SuccessorGenerator(std::size_t pits)
      : pits_(pits),
        next_{std::vector<StoneCount>(2 * (pits + 1)), Turn::south} {}

  template <typename Emit> void expand(const State &state, Emit emit) {
    if (state.turn == Turn::finished) {
      return;
    }
    const bool south_to_move = state.turn == Turn::south;
    const std::size_t own_start = south_to_move ? 0 : pits_ + 1;
    const std::size_t own_store = own_start + pits_;
    const std::size_t other_store =
        south_to_move ? state.cells.size() - 1 : pits_;
    for (std::size_t pit = own_start; pit < own_store; ++pit) {
      if (state.cells[pit] != 0) {
        next_ = state;
        play(pit, own_start, own_store, other_store);
        emit(pit - own_start, next_);
      }
    }
  }

private:
  std::size_t sow(std::size_t pit, std::size_t other_store) {
    auto &cells = next_.cells;
    const StoneCount stones = cells[pit];
    cells[pit] = 0;
    const std::size_t ring_size = cells.size() - 1;
    const auto full_laps = static_cast<StoneCount>(stones / ring_size);
    if (full_laps != 0) {
      // A lap returns to the source pit and visits every cell except s1.
      for (std::size_t i = 0; i < cells.size(); ++i) {
        if (i != other_store) {
          cells[i] += full_laps;
        }
      }
    }
    std::size_t landing = pit;
    for (std::size_t remaining = stones % ring_size; remaining != 0;
         --remaining) {
      landing = (landing + 1) % cells.size();
      if (landing == other_store) {
        landing = (landing + 1) % cells.size();
      }
      ++cells[landing];
    }
    return landing;
  }

  bool side_empty(std::size_t store) const {
    return std::none_of(next_.cells.begin() + (store - pits_),
                        next_.cells.begin() + store,
                        [](StoneCount stones) { return stones != 0; });
  }

  void collect(std::size_t store) {
    for (std::size_t pit = store - pits_; pit < store; ++pit) {
      next_.cells[store] += next_.cells[pit];
      next_.cells[pit] = 0;
    }
  }

  void play(std::size_t pit, std::size_t own_start, std::size_t own_store,
            std::size_t other_store) {
    auto &cells = next_.cells;
    const std::size_t landing = sow(pit, other_store);
    if (landing >= own_start && landing < own_store && cells[landing] == 1) {
      const std::size_t opposite = 2 * pits_ - landing;
      if (cells[opposite] != 0) {
        cells[own_store] += 1 + cells[opposite];
        cells[landing] = 0;
        cells[opposite] = 0;
      }
    }

    if (side_empty(own_store) || side_empty(other_store)) {
      collect(own_store);
      collect(other_store);
      next_.turn = Turn::finished;
    } else if (landing != own_store) {
      next_.turn = next_.turn == Turn::south ? Turn::north : Turn::south;
    }
  }

  std::size_t pits_;
  State next_;
};

} // namespace kalah
