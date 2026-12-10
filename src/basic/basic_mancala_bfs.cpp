#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <vector>

namespace {

using StoneCount = std::uint32_t;

enum class EndRule { no_move_loses, empty_own_pits_wins };

struct Options {
  std::size_t pits;
  StoneCount stones;
  EndRule end_rule = EndRule::no_move_loses;
};

// The first half contains the mover's pits and the second half the opponent's.
using State = std::vector<StoneCount>;

struct StateHash {
  std::size_t operator()(const State &state) const noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const StoneCount stones : state) {
      hash = (hash ^ stones) * 1099511628211ULL;
    }
    return static_cast<std::size_t>(hash);
  }
};

using StateSet = std::unordered_set<State, StateHash>;

struct SearchResult {
  StateSet visited;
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

StoneCount positive_integer(std::string_view text) {
  StoneCount value = 0;
  const auto end = text.data() + text.size();
  const auto [ptr, error] = std::from_chars(text.data(), end, value);
  if (error != std::errc{} || ptr != end || value == 0) {
    throw std::invalid_argument("M and N must be positive integers");
  }
  return value;
}

Options parse_options(int argc, char *argv[]) {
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

  Options options{pits, stones};
  for (int i = 3; i < argc; i += 2) {
    const std::string_view flag = argv[i];
    if (i + 1 == argc) {
      throw std::invalid_argument("Missing value for " + std::string(flag));
    }
    const std::string_view value = argv[i + 1];
    if (flag == "--end-rule" && value == "empty_own_pits_wins") {
      options.end_rule = EndRule::empty_own_pits_wins;
    } else if (flag == "--end-rule" && value == "no_move_loses") {
      options.end_rule = EndRule::no_move_loses;
    } else {
      throw std::invalid_argument("Invalid option or value for " +
                                  std::string(flag));
    }
  }
  return options;
}

std::size_t sow(std::vector<StoneCount> &cells, std::size_t selected) {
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

void print_progress(const SearchResult &result, std::size_t queued) {
  std::clog << "states = " << result.visited.size() << " | edges = " << result.edges
            << " | duplicate edges = " << result.duplicate_edges()
            << " | queue = " << queued << std::endl;
}

SearchResult enumerate(const Options &options) {
  const std::size_t pits = options.pits;
  const std::size_t side_width = pits + 1;
  const State initial(2 * pits, options.stones);

  SearchResult result;
  std::vector<const State *> current{&*result.visited.insert(initial).first};
  std::vector<const State *> next;
  std::vector<StoneCount> board(2 * side_width, 0);
  std::vector<StoneCount> sown(board.size());
  State candidate(initial.size());
  std::size_t expanded = 0;
  auto next_report = ProgressClock::now() + progress_interval;

  for (;;) {
    for (const State *state : current) {
      // Stores are part of the sowing ring. Only the pits persist in the key.
      std::copy_n(state->begin(), pits, board.begin());
      std::copy_n(state->begin() + pits, pits, board.begin() + side_width);
      const auto edges_before = result.edges;
      for (std::size_t pit = 0; pit < pits; ++pit) {
        if (board[pit] == 0) {
          continue;
        }
        ++result.edges;
        sown = board;
        const std::size_t landing = sow(sown, pit);
        const bool wins =
            options.end_rule == EndRule::empty_own_pits_wins &&
            std::all_of(sown.begin(), sown.begin() + pits,
                        [](StoneCount count) { return count == 0; });
        const bool extra_turn = !wins && landing == pits;
        result.extra_turn_edges += extra_turn;
        // On handoff, put the new mover's pits first. For an immediate win,
        // leave the empty pits first so the terminal state has no legal moves.
        const bool handoff = !wins && !extra_turn;
        const auto own = sown.begin();
        const auto opponent = own + side_width;
        std::copy_n(handoff ? opponent : own, pits, candidate.begin());
        std::copy_n(handoff ? own : opponent, pits, candidate.begin() + pits);
        const auto [position, inserted] = result.visited.insert(candidate);
        if (inserted) {
          // Rehashing invalidates iterators but preserves pointers to stored
          // states.
          next.push_back(&*position);
        }
      }
      result.terminal_states += result.edges == edges_before;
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
    const SearchResult result = enumerate(options);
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
  } catch (const std::invalid_argument &error) {
    std::cerr << error.what() << '\n' << usage;
    return 2;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
