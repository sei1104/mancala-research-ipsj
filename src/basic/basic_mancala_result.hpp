#pragma once

#include "../search_report.hpp"
#include "basic_mancala_search.hpp"

namespace mancala {

struct BfsSummary {
  std::uint64_t states;
  std::uint64_t edges;
  std::uint64_t extra_turn_edges;
  std::uint64_t terminal_states;
  std::uint64_t depth;
  double elapsed;
};

inline void report_bfs_result(const Options &options, std::string_view program,
                              const search_report::Resources &resources,
                              const BfsSummary &result,
                              const search_report::OutputOptions &output = {}) {
  const bool no_move_loses = options.end_rule == EndRule::no_move_loses;
  const search_report::Board board{
      options.pits, options.stones, "basic",
      no_move_loses ? "no_move_loses" : "empty_own_pits_wins",
      no_move_loses ? "nml" : "eopw"};

  std::ostringstream counters;
  counters << "state_count=" << result.states << '\n'
           << "edges=" << result.edges << '\n'
           << "duplicate_edges=" << result.edges - (result.states - 1) << '\n'
           << "extra_turn_edges=" << result.extra_turn_edges << '\n'
           << "terminal_states=" << result.terminal_states << '\n'
           << "bfs_depth=" << result.depth << '\n'
           << "elapsed_seconds=" << std::fixed << std::setprecision(9)
           << result.elapsed << '\n';
  const std::string summary = counters.str();
  std::cout << summary;
  search_report::save(board, program, resources, summary, output);
}

} // namespace mancala
