#pragma once

#include "kalah_rules.hpp"

#include <array>
#include <type_traits>

namespace kalah {

struct PackedKeyHash {
  template <typename Key> std::uint64_t operator()(const Key &key) const noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    for (std::uint64_t word : key) {
      hash = (hash ^ word) * 1099511628211ULL;
    }
    hash ^= hash >> 32;
    hash *= 0x9e3779b97f4a7c15ULL;
    return hash ^ (hash >> 32);
  }
};

struct ArrayStateCodec {
  using Key = State;
  using Hash = StateHash;

  void encode(const State &state, Key &key) const { key = state; }
  void decode(const Key &key, State &state) const { state = key; }
};

// Zero words selects a dynamically sized key. The low two bits encode Turn.
template <std::size_t Words> class PackedStateCodec {
public:
  using Word = std::uint64_t;
  using Key = std::conditional_t<Words == 0, std::vector<Word>,
                                 std::array<Word, Words>>;
  using Hash = PackedKeyHash;

  explicit PackedStateCodec(const Setup &setup)
      : cell_count_(2ULL * (setup.pits + 1)),
        bits_(bit_width(2ULL * setup.pits * setup.stones)),
        mask_((Word{1} << bits_) - 1) {}

  std::size_t word_count() const { return (2 + cell_count_ * bits_ + 63) / 64; }

  void encode(const State &state, Key &key) const {
    if constexpr (Words == 0) {
      key.resize(word_count());
    }
    std::fill(key.begin(), key.end(), Word{0});
    key[0] = static_cast<Word>(state.turn);
    Word offset = 2;
    for (StoneCount stones : state.cells) {
      const auto word = offset / 64;
      const auto shift = offset % 64;
      key[word] |= Word{stones} << shift;
      if (shift + bits_ > 64) {
        key[word + 1] |= Word{stones} >> (64 - shift);
      }
      offset += bits_;
    }
  }

  void decode(const Key &key, State &state) const {
    state.turn = static_cast<Turn>(key[0] & 3);
    Word offset = 2;
    for (StoneCount &stones : state.cells) {
      const auto word = offset / 64;
      const auto shift = offset % 64;
      Word field = key[word] >> shift;
      if (shift + bits_ > 64) {
        field |= key[word + 1] << (64 - shift);
      }
      stones = static_cast<StoneCount>(field & mask_);
      offset += bits_;
    }
  }

private:
  static unsigned bit_width(Word value) {
    unsigned bits = 0;
    for (; value != 0; value >>= 1) {
      ++bits;
    }
    return bits;
  }

  Word cell_count_;
  unsigned bits_;
  Word mask_;
};

template <typename Run> void with_sequential_codec(const Setup &setup, Run run) {
  const PackedStateCodec<1> packed(setup);
  if (packed.word_count() == 1) {
    run(packed);
  } else {
    run(ArrayStateCodec{});
  }
}

template <typename Run> void with_sparse_codec(const Setup &setup, Run run) {
  const PackedStateCodec<0> wide(setup);
  switch (wide.word_count()) {
    case 1:
      run(PackedStateCodec<1>(setup));
      break;
    case 2:
      run(PackedStateCodec<2>(setup));
      break;
    case 3:
      run(PackedStateCodec<3>(setup));
      break;
    case 4:
      run(PackedStateCodec<4>(setup));
      break;
    default:
      run(wide);
      break;
  }
}

} // namespace kalah
