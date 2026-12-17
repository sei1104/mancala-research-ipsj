#include "kalah_bfs.hpp"

#include <chrono>
#include <exception>
#include <iostream>
#include <string_view>
#include <vector>

namespace {

using kalah::State;
using kalah::Turn;

constexpr std::string_view usage = "Usage: kalah_bfs M N [--dump-states PREFIX]\n";

struct SearchResult {
  kalah::StateSet visited;
  kalah::BfsCounts counts;
  std::size_t depth = 0;
};

SearchResult enumerate(const kalah::Setup &setup) {
  SearchResult result;
  std::vector<const State *> current{
      &*result.visited.insert(kalah::initial_state(setup)).first};
  std::vector<const State *> next;
  kalah::SuccessorGenerator successors(setup.pits);

  for (;;) {
    for (const State *state : current) {
      if (state->turn == Turn::finished) {
        result.counts.record_terminal(*state, setup.pits);
        continue;
      }

      successors.expand(*state, [&](std::size_t, const State &candidate) {
        ++result.counts.edges;
        result.counts.extra_turn_edges += candidate.turn == state->turn;
        const auto [position, inserted] = result.visited.insert(candidate);
        if (inserted) {
          // Rehashing preserves pointers to stored states.
          next.push_back(&*position);
        }
      });
    }
    if (next.empty()) {
      return result;
    }
    ++result.depth;
    current.swap(next);
    next.clear();
  }
}

} // namespace

int main(int argc, char *argv[]) {
  if (argc == 2 && std::string_view(argv[1]) == "--help") {
    std::cout << usage;
    return 0;
  }

  try {
    const auto started = std::chrono::steady_clock::now();
    const kalah::BfsOptions options = kalah::parse_bfs_options(argc, argv);
    const SearchResult result = enumerate(options.setup);
    const std::chrono::duration<double> elapsed =
        std::chrono::steady_clock::now() - started;
    if (!options.dump_prefix.empty()) {
      kalah::dump_states(options.dump_prefix + ".txt", result.visited);
    }
    kalah::report_bfs_result(
        options, "kalah_bfs", search_report::sequential_resources(),
        result.counts, result.visited.size(), result.depth, elapsed.count());
  } catch (const std::invalid_argument &error) {
    std::cerr << error.what() << '\n' << usage;
    return 2;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
