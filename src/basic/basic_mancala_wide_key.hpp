#pragma once

#include "basic_mancala_search.hpp"

#include <array>
#include <bit>
#include <type_traits>

namespace mancala {

// Words == 0 permits larger boards while keeping the same bit layout.
template <std::size_t Words> class WideStateCodec {
public:
  using Word = std::uint64_t;
  using Key = std::conditional_t<Words == 0, std::vector<Word>,
                                 std::array<Word, Words>>;

  explicit WideStateCodec(const Options &options)
      : pits_(options.pits),
        bits_(std::bit_width(2ULL * options.pits * options.stones)),
        mask_((Word{1} << bits_) - 1) {}

  std::size_t word_count() const { return (2ULL * pits_ * bits_ + 63) / 64; }

  Key initial(StoneCount stones) const {
    Key key{};
    if constexpr (Words == 0) {
      key.resize(word_count());
    }
    for (std::size_t i = 0; i < 2 * pits_; ++i) {
      write(key, i, stones);
    }
    return key;
  }

  void encode(const StoneCount *own, const StoneCount *opponent,
              Key &key) const {
    std::fill(key.begin(), key.end(), Word{0});
    for (std::size_t i = 0; i < pits_; ++i) {
      write(key, i, own[i]);
      write(key, pits_ + i, opponent[i]);
    }
  }

  void decode(const Key &key, StoneCount *own, StoneCount *opponent) const {
    for (std::size_t i = 0; i < pits_; ++i) {
      own[i] = read(key, i);
      opponent[i] = read(key, pits_ + i);
    }
  }

private:
  void write(Key &key, std::size_t pit, Word stones) const {
    const auto bit = static_cast<Word>(pit) * bits_;
    const auto word = bit / 64;
    const auto shift = bit % 64;
    key[word] |= stones << shift;
    if (shift + bits_ > 64) {
      key[word + 1] |= stones >> (64 - shift);
    }
  }

  StoneCount read(const Key &key, std::size_t pit) const {
    const auto bit = static_cast<Word>(pit) * bits_;
    const auto word = bit / 64;
    const auto shift = bit % 64;
    Word stones = key[word] >> shift;
    if (shift + bits_ > 64) {
      stones |= key[word + 1] << (64 - shift);
    }
    return static_cast<StoneCount>(stones & mask_);
  }

  std::size_t pits_;
  unsigned bits_;
  Word mask_;
};

template <typename Run>
void with_ygm_state_codec(const Options &options, Run run) {
  const PackedStateCodec packed(options);
  if (packed.fits()) {
    run(packed);
    return;
  }

  const WideStateCodec<0> wide(options);
  switch (wide.word_count()) {
  case 2:
    run(WideStateCodec<2>(options));
    break;
  case 3:
    run(WideStateCodec<3>(options));
    break;
  case 4:
    run(WideStateCodec<4>(options));
    break;
  default:
    run(wide);
    break;
  }
}

} // namespace mancala
