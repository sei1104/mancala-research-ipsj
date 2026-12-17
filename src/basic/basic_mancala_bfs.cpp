#include "basic_mancala_search.hpp"

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

using mancala::Options;
using mancala::StateSet;
using mancala::SuccessorGenerator;

template <typename Key>
struct SearchResult {
  StateSet<Key> visited;
  std::size_t depth = 0;
  std::uint64_t edges = 0;
  std::uint64_t extra_turn_edges = 0;
  std::size_t terminal_states = 0;

  std::uint64_t duplicate_edges() const {
    // Every discovered state except the initial one accounts for one new edge.
    return edges - (visited.size() - 1);
  }
};

using ProgressClock = std::chrono::steady_clock;
constexpr auto progress_interval = std::chrono::seconds{1};
constexpr std::size_t progress_check_states = 4096;

constexpr std::string_view usage =
    "Usage: basic_mancala_bfs M N "
    "[--end-rule no_move_loses|empty_own_pits_wins]\n";

Options parse_options(int argc, char *argv[]) {
  Options options = mancala::parse_board(argc, argv);
  for (int i = 3; i < argc; i += 2) {
    const std::string_view flag = argv[i];
    if (i + 1 == argc) {
      throw std::invalid_argument("Missing value for " + std::string(flag));
    }
    options.end_rule = mancala::parse_end_rule(flag, argv[i + 1]);
  }
  return options;
}

template <typename Key>
void print_progress(const SearchResult<Key> &result, std::size_t queued) {
  std::clog << "states = " << result.visited.size() << " | edges = " << result.edges
            << " | duplicate edges = " << result.duplicate_edges()
            << " | queue = " << queued << std::endl;
}

template <typename Codec>
SearchResult<typename Codec::Key> enumerate(const Options &options,
                                            const Codec &codec) {
  using Key = typename Codec::Key;
  const Key initial = codec.initial(options.stones);

  SearchResult<Key> result;
  std::vector<const Key *> current{&*result.visited.insert(initial).first};
  std::vector<const Key *> next;
  SuccessorGenerator successors(options.pits, codec);
  std::size_t expanded = 0;
  auto next_report = ProgressClock::now() + progress_interval;

  for (;;) {
    for (const Key *state : current) {
      const bool has_legal_move = successors.expand(
          *state, options.end_rule, [&](const Key &candidate, bool extra_turn) {
            ++result.edges;
            result.extra_turn_edges += extra_turn;
            const auto [position, inserted] = result.visited.insert(candidate);
            if (inserted) {
              // Rehashing preserves pointers to stored states.
              next.push_back(&*position);
            }
          });
      result.terminal_states += !has_legal_move;
      ++expanded;
      if (expanded % progress_check_states == 0) {
        const auto now = ProgressClock::now();
        if (now >= next_report) {
          print_progress(result, result.visited.size() - expanded);
          next_report = now + progress_interval;
        }
      }
    }
    if (next.empty()) {
      return result;
    }
    ++result.depth;
    current.swap(next);
    next.clear();
  }
}

timespec unix_time() {
  timespec timestamp{};
  if (clock_gettime(CLOCK_REALTIME, &timestamp) == -1) {
    throw std::system_error(errno, std::generic_category(),
                            "Cannot read Unix time");
  }
  return timestamp;
}

} // namespace

int main(int argc, char *argv[]) {
  if (argc == 2 && std::string_view(argv[1]) == "--help") {
    std::cout << usage;
    return 0;
  }

  try {
    const auto started = unix_time();
    const Options options = parse_options(argc, argv);
    mancala::with_state_codec(options, [&](const auto &codec) {
      const auto result = enumerate(options, codec);
      const auto finished = unix_time();
      const double elapsed = std::difftime(finished.tv_sec, started.tv_sec) +
                             (finished.tv_nsec - started.tv_nsec) / 1e9;

      print_progress(result, 0);
      std::cout << "state_count=" << result.visited.size() << '\n'
                << "edges=" << result.edges << '\n'
                << "duplicate_edges=" << result.duplicate_edges() << '\n'
                << "extra_turn_edges=" << result.extra_turn_edges << '\n'
                << "terminal_states=" << result.terminal_states << '\n'
                << "bfs_depth=" << result.depth << '\n'
                << "elapsed_seconds=" << std::fixed << std::setprecision(9)
                << elapsed << '\n';
    });
  } catch (const std::invalid_argument &error) {
    std::cerr << error.what() << '\n' << usage;
    return 2;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
