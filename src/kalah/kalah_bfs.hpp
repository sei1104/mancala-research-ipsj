#pragma once

#include "../search_report.hpp"
#include "kalah_packed_key.hpp"

#include <fstream>
#include <iomanip>
#include <ostream>
#include <string>
#include <unordered_set>

namespace kalah {

template <typename Codec>
using StateSet = std::unordered_set<typename Codec::Key, typename Codec::Hash>;

struct BfsOptions {
  Setup setup;
  std::string dump_prefix;
  bool metrics = false;
  bool sparse = false;
};

inline BfsOptions parse_bfs_options(int argc, char *argv[],
                                    bool ygm_options = false) {
  BfsOptions options{parse_setup(argc < 3 ? argc : 3, argv), {}};
  bool visited_set = false;
  for (int i = 3; i < argc; ++i) {
    const std::string_view flag = argv[i];
    if (ygm_options && flag == "--metrics") {
      options.metrics = true;
    } else if (ygm_options && flag == "--visited" && !visited_set && i + 1 < argc) {
      const std::string_view mode = argv[++i];
      if (mode != "dense" && mode != "sparse") {
        throw std::invalid_argument("Expected --visited dense or sparse");
      }
      options.sparse = mode == "sparse";
      visited_set = true;
    } else if (flag == "--dump-states" && options.dump_prefix.empty() &&
               i + 1 < argc) {
      const std::string_view prefix = argv[++i];
      if (prefix.empty() || prefix.substr(0, 2) == "--") {
        throw std::invalid_argument("Expected --dump-states PREFIX");
      }
      options.dump_prefix = prefix;
    } else {
      throw std::invalid_argument("Invalid option or missing value: " +
                                  std::string(flag));
    }
  }
  return options;
}

struct BfsCounts {
  std::uint64_t edges = 0;
  std::uint64_t extra_turn_edges = 0;
  std::uint64_t south_wins = 0;
  std::uint64_t north_wins = 0;
  std::uint64_t draws = 0;

  void record_terminal(const State &state, std::size_t pits) {
    switch (winner(state, pits)) {
      case Winner::south:
        ++south_wins;
        break;
      case Winner::north:
        ++north_wins;
        break;
      case Winner::draw:
        ++draws;
        break;
    }
  }
};

template <typename Codec> class CodedSuccessors {
public:
  using Key = typename Codec::Key;

  CodedSuccessors(const Setup &setup, const Codec &codec)
      : codec_(codec), pits_(setup.pits), state_(initial_state(setup)),
        generator_(pits_) {}

  Key initial() const {
    Key key{};
    codec_.encode(state_, key);
    return key;
  }

  template <typename Emit>
  void expand(const Key &key, BfsCounts &counts, Emit emit) {
    codec_.decode(key, state_);
    if (state_.turn == Turn::finished) {
      counts.record_terminal(state_, pits_);
      return;
    }
    generator_.expand(state_, [&](std::size_t, const State &candidate) {
      ++counts.edges;
      counts.extra_turn_edges += candidate.turn == state_.turn;
      codec_.encode(candidate, candidate_);
      emit(candidate_);
    });
  }

private:
  const Codec &codec_;
  std::size_t pits_;
  State state_;
  SuccessorGenerator generator_;
  Key candidate_{};
};

inline void report_bfs_result(
    const BfsOptions &options, std::string_view program,
    const search_report::Resources &resources, const BfsCounts &counts,
    std::uint64_t states, std::uint64_t depth, double elapsed,
    const search_report::ReportData &extra = {}) {
  // Exactly one edge discovered each state other than the root.
  const auto duplicate_edges = counts.edges - (states - 1);
  const auto terminal_states = counts.south_wins + counts.north_wins + counts.draws;
  std::ostringstream out;
  out << "state_count=" << states << '\n'
      << "edges=" << counts.edges << '\n'
      << "duplicate_edges=" << duplicate_edges << '\n'
      << "extra_turn_edges=" << counts.extra_turn_edges << '\n'
      << "terminal_states=" << terminal_states << '\n'
      << "south_wins=" << counts.south_wins << '\n'
      << "north_wins=" << counts.north_wins << '\n'
      << "draws=" << counts.draws << '\n'
      << "bfs_depth=" << depth << '\n'
      << "elapsed_seconds=" << std::fixed << std::setprecision(9) << elapsed << '\n';

  std::cout << out.str();
  const auto &setup = options.setup;
  const std::vector<search_report::Field> fields{
      search_report::uint_field("state_count", states),
      search_report::uint_field("edges", counts.edges),
      search_report::uint_field("duplicate_edges", duplicate_edges),
      search_report::uint_field("extra_turn_edges", counts.extra_turn_edges),
      search_report::uint_field("terminal_states", terminal_states),
      search_report::uint_field("south_wins", counts.south_wins),
      search_report::uint_field("north_wins", counts.north_wins),
      search_report::uint_field("draws", counts.draws),
      search_report::uint_field("bfs_depth", depth),
      search_report::double_field("elapsed_seconds", elapsed)};

  search_report::ReportData data = extra;
  if (data.ranks.empty()) {
    search_report::RankMetrics rank{};
    rank.rank = 0;
    rank.node_id = 0;
    rank.local_rank = 0;
    rank.expanded_states = states;
    rank.elapsed_seconds = elapsed;
    rank.peak_rss_bytes = resources.max_peak_rss_bytes;
    data.ranks.push_back(rank);
  }
  if (data.elapsed_scope.empty()) {
    data.elapsed_scope =
        "From before argument parsing through BFS completion; state output excluded";
  }
  if (data.timing_clock.empty()) {
    data.timing_clock = "std::chrono::steady_clock";
  }
  search_report::save({setup.pits, setup.stones, "kalah", "kalah", {}}, program,
                      resources, fields, {!options.dump_prefix.empty(), options.metrics}, data);
}

template <typename Codec, typename ForEach>
void dump_states(const std::string &path, const Setup &setup, const Codec &codec,
                 ForEach for_each) {
  std::ofstream out(path);
  if (!out) {
    throw std::runtime_error("Could not open state dump: " + path);
  }
  State state = initial_state(setup);
  for_each([&](const typename Codec::Key &key) {
    codec.decode(key, state);
    out << static_cast<unsigned>(state.turn);
    for (StoneCount stones : state.cells) {
      out << ' ' << stones;
    }
    out << '\n';
  });
  out.close();
  if (!out) {
    throw std::runtime_error("Could not write state dump: " + path);
  }
}

} // namespace kalah
