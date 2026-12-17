#pragma once

#include "../search_report.hpp"
#include "kalah_rules.hpp"

#include <fstream>
#include <iomanip>
#include <ostream>
#include <string>
#include <unordered_set>

namespace kalah {

using StateSet = std::unordered_set<State, StateHash>;

struct BfsOptions {
  Setup setup;
  std::string dump_prefix;
};

inline BfsOptions parse_bfs_options(int argc, char *argv[]) {
  if (argc != 5) {
    return {parse_setup(argc, argv), {}};
  }
  const Setup setup = parse_setup(3, argv);
  const std::string_view prefix = argv[4];
  if (std::string_view(argv[3]) != "--dump-states" || prefix.empty() ||
      prefix.substr(0, 2) == "--") {
    throw std::invalid_argument("Expected --dump-states PREFIX");
  }
  return {setup, std::string(prefix)};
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

inline void report_bfs_result(const BfsOptions &options, std::string_view program,
                              const search_report::Resources &resources,
                              const BfsCounts &counts, std::uint64_t states,
                              std::uint64_t depth, double elapsed) {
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

  const std::string summary = out.str();
  std::cout << summary;
  const auto &setup = options.setup;
  search_report::save({setup.pits, setup.stones, "kalah", "kalah", {}}, program,
                      resources, summary, {!options.dump_prefix.empty()});
}

inline void dump_states(const std::string &path, const StateSet &visited) {
  std::ofstream out(path);
  if (!out) {
    throw std::runtime_error("Could not open state dump: " + path);
  }
  for (const State &state : visited) {
    out << static_cast<unsigned>(state.turn);
    for (StoneCount stones : state.cells) {
      out << ' ' << stones;
    }
    out << '\n';
  }
  out.close();
  if (!out) {
    throw std::runtime_error("Could not write state dump: " + path);
  }
}

} // namespace kalah
