#pragma once

#include <algorithm>
#include <bitset>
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
using PitCounts = std::vector<StoneCount>;
using PackedState = std::bitset<64>;

struct StateHash {
  std::uint64_t operator()(const PitCounts &state) const noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const StoneCount stones : state) {
      hash = (hash ^ stones) * 1099511628211ULL;
    }
    return hash;
  }

  std::uint64_t operator()(const PackedState &state) const noexcept {
    // Mix the high bits into the low bits before assigning an owner rank.
    std::uint64_t key = state.to_ullong();
    key = (key ^ (key >> 30)) * 0xbf58476d1ce4e5b9ULL;
    key = (key ^ (key >> 27)) * 0x94d049bb133111ebULL;
    return key ^ (key >> 31);
  }
};

template <typename Key>
using StateSet = std::unordered_set<Key, StateHash>;

class ArrayStateCodec {
 public:
  using Key = PitCounts;

  explicit ArrayStateCodec(std::size_t pits) : pits_(pits) {}

  Key initial(StoneCount stones) const { return Key(2 * pits_, stones); }

  void decode(const Key &key, StoneCount *own, StoneCount *opponent) const {
    std::copy_n(key.data(), pits_, own);
    std::copy_n(key.data() + pits_, pits_, opponent);
  }

  void encode(const StoneCount *own, const StoneCount *opponent, Key &key) const {
    std::copy_n(own, pits_, key.data());
    std::copy_n(opponent, pits_, key.data() + pits_);
  }

 private:
  std::size_t pits_;
};

class PackedStateCodec {
 public:
  using Key = PackedState;

  explicit PackedStateCodec(const Options &options)
      : pits_(options.pits),
        bits_(bit_width(2ULL * options.pits * options.stones)),
        mask_((std::uint64_t{1} << bits_) - 1) {}

  bool fits() const { return 2ULL * pits_ * bits_ <= 64; }

  Key initial(StoneCount stones) const {
    std::uint64_t key = 0;
    for (std::size_t i = 0; i < 2 * pits_; ++i) {
      key = (key << bits_) | stones;
    }
    return Key{key};
  }

  void decode(const Key &key, StoneCount *own, StoneCount *opponent) const {
    std::uint64_t bits = key.to_ullong();
    unpack_side(bits, own);
    unpack_side(bits, opponent);
  }

  void encode(const StoneCount *own, const StoneCount *opponent, Key &key) const {
    key = Key{pack_side(own) | (pack_side(opponent) << (pits_ * bits_))};
  }

 private:
  static unsigned bit_width(std::uint64_t stones) {
    unsigned bits = 0;
    for (; stones != 0; stones >>= 1) {
      ++bits;
    }
    return bits;
  }

  std::uint64_t pack_side(const StoneCount *pits) const {
    std::uint64_t key = 0;
    for (std::size_t i = pits_; i != 0; --i) {
      key = (key << bits_) | pits[i - 1];
    }
    return key;
  }

  void unpack_side(std::uint64_t &key, StoneCount *pits) const {
    for (std::size_t i = 0; i < pits_; ++i) {
      pits[i] = static_cast<StoneCount>(key & mask_);
      key >>= bits_;
    }
  }

  std::size_t pits_;
  unsigned bits_;
  std::uint64_t mask_;
};

template <typename Run>
void with_state_codec(const Options &options, Run run) {
  const PackedStateCodec packed(options);
  if (packed.fits()) {
    run(packed);
  } else {
    run(ArrayStateCodec(options.pits));
  }
}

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

template <typename Codec>
class SuccessorGenerator {
 public:
  using Key = typename Codec::Key;

  SuccessorGenerator(std::size_t pits, const Codec &codec)
      : pits_(pits), side_width_(pits + 1), codec_(codec),
        board_(2 * side_width_, 0), sown_(board_.size()),
        candidate_(codec_.initial(0)) {}

  template <typename Emit>
  bool expand(const Key &state, EndRule end_rule, Emit emit) {
    // Stores are part of the sowing ring. Only the pits persist in the key.
    codec_.decode(state, board_.data(), board_.data() + side_width_);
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
      const auto own = sown_.data();
      const auto opponent = own + side_width_;
      codec_.encode(handoff ? opponent : own, handoff ? own : opponent,
                    candidate_);
      emit(candidate_, extra_turn);
    }
    return has_legal_move;
  }

 private:
  std::size_t pits_;
  std::size_t side_width_;
  Codec codec_;
  PitCounts board_;
  PitCounts sown_;
  Key candidate_;
};

} // namespace mancala
