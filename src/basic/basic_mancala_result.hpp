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

inline void report_bfs_result(
    const Options &options, std::string_view program,
    const search_report::Resources &resources, const BfsSummary &result,
    const search_report::OutputOptions &output = {},
    const search_report::ReportData &extra = {}) {
  const bool no_move_loses = options.end_rule == EndRule::no_move_loses;
  const search_report::Board board{
      options.pits, options.stones, "basic",
      no_move_loses ? "no_move_loses" : "empty_own_pits_wins",
      no_move_loses ? "nml" : "eopw"};
  const auto duplicate_edges = result.edges - (result.states - 1);

  std::cout << "state_count=" << result.states << '\n'
            << "edges=" << result.edges << '\n'
            << "duplicate_edges=" << duplicate_edges << '\n'
            << "extra_turn_edges=" << result.extra_turn_edges << '\n'
            << "terminal_states=" << result.terminal_states << '\n'
            << "bfs_depth=" << result.depth << '\n'
            << "elapsed_seconds=" << std::fixed << std::setprecision(9)
            << result.elapsed << '\n';

  const std::vector<search_report::Field> fields{
      search_report::uint_field("state_count", result.states),
      search_report::uint_field("edges", result.edges),
      search_report::uint_field("duplicate_edges", duplicate_edges),
      search_report::uint_field("extra_turn_edges", result.extra_turn_edges),
      search_report::uint_field("terminal_states", result.terminal_states),
      search_report::uint_field("bfs_depth", result.depth),
      search_report::double_field("elapsed_seconds", result.elapsed)};

  search_report::ReportData data = extra;
  if (data.ranks.empty()) {
    search_report::RankMetrics rank{};
    rank.rank = 0;
    rank.node_id = 0;
    rank.local_rank = 0;
    rank.expanded_states = result.states;
    rank.elapsed_seconds = result.elapsed;
    rank.peak_rss_bytes = resources.max_peak_rss_bytes;
    data.ranks.push_back(rank);
  }
  if (data.elapsed_scope.empty()) {
    data.elapsed_scope =
        "From before argument parsing through BFS completion; output excluded";
  }
  if (data.timing_clock.empty()) {
    data.timing_clock = "wall_clock";
  }
  search_report::save(board, program, resources, fields, output, data);
}

} // namespace mancala
