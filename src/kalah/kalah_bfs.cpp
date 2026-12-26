#include "kalah_bfs.hpp"

#include <chrono>
#include <exception>
#include <iostream>
#include <string_view>
#include <vector>

namespace {

constexpr std::string_view usage = "Usage: kalah_bfs M N [--experiment NAME] [--dump-states PREFIX]\n";

template <typename Codec> struct SearchResult {
  kalah::StateSet<Codec> visited;
  kalah::BfsCounts counts;
  std::size_t depth = 0;
};

template <typename Codec>
SearchResult<Codec> enumerate(const kalah::Setup &setup, const Codec &codec) {
  using Key = typename Codec::Key;
  SearchResult<Codec> result;
  kalah::CodedSuccessors successors(setup, codec);
  std::vector<const Key *> current{
      &*result.visited.insert(successors.initial()).first};
  std::vector<const Key *> next;

  for (;;) {
    for (const Key *key : current) {
      successors.expand(*key, result.counts, [&](const Key &candidate) {
        const auto [position, inserted] = result.visited.insert(candidate);
        if (inserted) {
          // Rehashing preserves pointers to stored keys.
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
  search_report::begin(argc, argv);
  if (argc == 2 && std::string_view(argv[1]) == "--help") {
    std::cout << usage;
    return 0;
  }

  try {
    search_report::parse_experiment(argc, argv);
    const auto started = std::chrono::steady_clock::now();
    const kalah::BfsOptions options = kalah::parse_bfs_options(argc, argv);
    kalah::with_sequential_codec(options.setup, [&](const auto &codec) {
      const auto result = enumerate(options.setup, codec);
      const std::chrono::duration<double> elapsed =
          std::chrono::steady_clock::now() - started;
      if (!options.dump_prefix.empty()) {
        kalah::dump_states(options.dump_prefix + ".txt", options.setup, codec,
                           [&](auto visit) {
                             for (const auto &key : result.visited) {
                               visit(key);
                             }
                           });
      }
      kalah::report_bfs_result(
          options, "kalah_bfs", search_report::sequential_resources(),
          result.counts, result.visited.size(), result.depth, elapsed.count());
    });
  } catch (const std::invalid_argument &error) {
    std::cerr << error.what() << '\n' << usage;
    return 2;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
