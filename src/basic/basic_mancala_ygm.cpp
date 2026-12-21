#include "../mpi_search_resources.hpp"
#include "basic_mancala_dense_key.hpp"
#include "basic_mancala_result.hpp"
#include "basic_mancala_wide_key.hpp"

#include <array>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <type_traits>
#include <unordered_map>
#include <variant>

#include <cereal/types/array.hpp>
#include <cereal/types/vector.hpp>
#include <mpi.h>
#include <ygm/comm.hpp>
#include <ygm/container/array.hpp>

namespace {

using mancala::StateHash;

struct KeyHash {
  std::uint64_t operator()(const mancala::PackedState &key) const noexcept {
    return StateHash{}(key);
  }

  template <typename Words>
  std::uint64_t operator()(const Words &key) const noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const std::uint64_t word : key) {
      hash = (hash ^ word) * 1099511628211ULL;
    }
    return StateHash{}(mancala::PackedState{hash});
  }
};

template <typename Key>
using VisitedMap = std::unordered_map<Key, std::monostate, KeyHash>;

constexpr std::string_view usage =
    "Usage: basic_mancala_ygm M N "
    "[--end-rule no_move_loses|empty_own_pits_wins] "
    "[--metrics] [--dump-states PREFIX]\n";

struct Options {
  mancala::Options game;
  bool metrics = false;
  std::string dump_prefix;
};

Options parse_options(int argc, char *argv[]) {
  Options options{mancala::parse_board(argc, argv), false, {}};
  for (int i = 3; i < argc; ++i) {
    const std::string_view flag = argv[i];
    if (flag == "--metrics") {
      options.metrics = true;
      continue;
    }
    if (++i == argc) {
      throw std::invalid_argument("Missing value for " + std::string(flag));
    }
    const std::string_view value = argv[i];
    if (flag == "--dump-states" && !value.empty() && !value.starts_with("--")) {
      options.dump_prefix = value;
    } else {
      options.game.end_rule = mancala::parse_end_rule(flag, value);
    }
  }
  return options;
}

std::uint64_t wire_key(const mancala::PackedState &state) {
  return state.to_ullong();
}

template <typename Key> const Key &wire_key(const Key &state) {
  return state;
}

template <typename Key> class SparseVisited {
public:
  using FrontierEntry = const Key *;
  std::vector<FrontierEntry> next;

  explicit SparseVisited(ygm::comm &world)
      : world_(world), self_(world.make_ygm_ptr(*this)) {}

  int owner(const Key &state) const { return KeyHash{}(state) % world_.size(); }

  void discover(const Key &state, int destination) {
    if (destination == world_.rank()) {
      insert(state);
    } else {
      using WireKey = std::decay_t<decltype(wire_key(state))>;
      world_.async(destination,
                   [](ygm::ygm_ptr<SparseVisited> target, const WireKey &key) {
                     target->insert(key);
                   },
                   self_, wire_key(state));
    }
  }

  static const Key &key(FrontierEntry state) { return *state; }
  std::uint64_t count() const { return visited_.size(); }

  template <typename Visit> void for_each(Visit visit) {
    for (const auto &entry : visited_) {
      visit(entry.first);
    }
  }

private:
  void insert(const Key &state) {
    const auto [position, inserted] = visited_.try_emplace(state);
    if (inserted) {
      // Rehashing preserves pointers to stored states.
      next.push_back(&position->first);
    }
  }

  VisitedMap<Key> visited_;
  ygm::comm &world_;
  ygm::ygm_ptr<SparseVisited> self_;
};

class DenseVisited {
public:
  using FrontierEntry = mancala::DenseStateCodec::Key;
  std::vector<FrontierEntry> next;

  DenseVisited(ygm::comm &world, FrontierEntry size)
      : visited_(world, FrontierEntry{0}, std::uint8_t{0}),
        self_(world.make_ygm_ptr(*this)) {
    visited_.resize(size, std::uint8_t{0});
  }

  int owner(FrontierEntry state) const {
    return visited_.partitioner.owner(state);
  }

  void discover(FrontierEntry state, int) {
    visited_.async_visit(
        state,
        [](FrontierEntry id, std::uint8_t &seen, ygm::ygm_ptr<DenseVisited> target) {
          if (seen == 0) {
            seen = 1;
            target->next.push_back(id);
            ++target->count_;
          }
        },
        self_);
  }

  static FrontierEntry key(FrontierEntry state) { return state; }
  std::uint64_t count() const { return count_; }

  template <typename Visit> void for_each(Visit visit) {
    visited_.local_for_all([&](FrontierEntry state, const std::uint8_t &seen) {
      if (seen != 0) {
        visit(state);
      }
    });
  }

private:
  ygm::container::array<std::uint8_t, FrontierEntry> visited_;
  std::uint64_t count_ = 0;
  ygm::ygm_ptr<DenseVisited> self_;
};

template <typename Codec, typename Visited>
void dump_states(const std::string &prefix, int rank,
                 Visited &visited, std::size_t pits, const Codec &codec) {
  const std::string path = prefix + ".rank" + std::to_string(rank) + ".txt";
  std::ofstream out(path);
  if (!out) {
    throw std::runtime_error("Could not open state dump: " + path);
  }
  mancala::PitCounts state(2 * pits);
  visited.for_each([&](const typename Codec::Key &key) {
    codec.decode(key, state.data(), state.data() + pits);
    out << state.front();
    for (std::size_t i = 1; i < state.size(); ++i) {
      out << ' ' << state[i];
    }
    out << '\n';
  });
  out.close();
  if (!out) {
    throw std::runtime_error("Could not write state dump: " + path);
  }
}

template <typename Codec, typename Visited>
void enumerate(ygm::comm &world, const Options &options, const Codec &codec,
               Visited &visited) {
  using Key = typename Codec::Key;
  const MPI_Comm mpi_comm = world.get_mpi_comm();
  const int rank = world.rank();
  mancala::SuccessorGenerator successors(options.game.pits, codec);
  const Key initial = codec.initial(options.game.stones);
  std::vector<typename Visited::FrontierEntry> current;
  std::uint64_t edges = 0;
  std::uint64_t extra_turn_edges = 0;
  std::uint64_t terminals = 0;
  std::uint64_t depth = 0;
  std::uint64_t width = 1;
  std::uint64_t same_rank = 0;
  std::uint64_t same_node = 0;
  std::uint64_t other_node = 0;
  double layer_sync_seconds = 0;

  world.cf_barrier();
  const double started = MPI_Wtime();
  if (visited.owner(initial) == rank) {
    visited.discover(initial, rank);
  }
  world.barrier();
  current.swap(visited.next);

  for (;;) {
    if (options.metrics && world.rank0()) {
      std::clog << "depth=" << depth << " frontier=" << width << '\n';
    }
    for (const auto &state : current) {
      const bool has_legal_move = successors.expand(
          Visited::key(state), options.game.end_rule,
          [&](const Key &candidate, bool extra_turn) {
            ++edges;
            extra_turn_edges += extra_turn;
            const int destination = visited.owner(candidate);
            if (options.metrics) {
              if (destination == rank) {
                ++same_rank;
              } else {
                const bool is_local = world.layout().is_local(destination);
                same_node += is_local;
                other_node += !is_local;
              }
            }
            visited.discover(candidate, destination);
          });
      terminals += !has_legal_move;
    }

    // A rank with an empty current layer can still receive new states.
    const double sync_started = options.metrics ? MPI_Wtime() : 0.0;
    world.barrier();
    const std::uint64_t local_width = visited.next.size();
    MPI_Allreduce(&local_width, &width, 1, MPI_UINT64_T, MPI_SUM, mpi_comm);
    if (options.metrics) {
      layer_sync_seconds += MPI_Wtime() - sync_started;
    }
    if (width == 0) {
      break;
    }
    current.swap(visited.next);
    visited.next.clear();
    ++depth;
  }
  const double local_elapsed = MPI_Wtime() - started;

  const std::array<std::uint64_t, 4> counts{visited.count(), edges,
                                          extra_turn_edges, terminals};
  std::array<std::uint64_t, 4> total{};
  double elapsed = 0;u
  MPI_Reduce(counts.data(), total.data(), counts.size(), MPI_UINT64_T, MPI_SUM,
             0, mpi_comm);
  MPI_Reduce(&local_elapsed, &elapsed, 1, MPI_DOUBLE, MPI_MAX, 0, mpi_comm);

  if (!options.dump_prefix.empty()) {
    dump_states(options.dump_prefix, rank, visited, options.game.pits,
                codec);
    world.cf_barrier();
  }
  if (options.metrics) {
    std::ostringstream metrics;
    metrics << "rank=" << rank << " expanded=" << visited.count()
            << " candidates_same_rank=" << same_rank
            << " candidates_same_node=" << same_node
            << " candidates_other_node=" << other_node
            << " layer_sync_seconds=" << layer_sync_seconds << '\n';
    std::clog << metrics.str();
  }
  const auto resources = search_report::mpi_resources(world);
  if (world.rank0()) {
    const auto [states, all_edges, all_extra_turns, all_terminals] = total;
    mancala::report_bfs_result(
        options.game, "basic_mancala_ygm", resources,
        {states, all_edges, all_extra_turns, all_terminals, depth, elapsed},
        {!options.dump_prefix.empty(), options.metrics});
  }
}

} // namespace

int main(int argc, char *argv[]) {
  ygm::comm world(&argc, &argv);
  if (argc == 2 && std::string_view(argv[1]) == "--help") {
    if (world.rank0()) {
      std::cout << usage;
    }
    return 0;
  }

  Options options{};
  try {
    options = parse_options(argc, argv);
  } catch (const std::invalid_argument &error) {
    if (world.rank0()) {
      std::cerr << error.what() << '\n' << usage;
    }
    return 2;
  }

  try {
    if (mancala::DenseStateCodec::supports(options.game)) {
      const mancala::DenseStateCodec codec(options.game);
      const auto size = codec.state_space_size();
      world.cerr0("[setup] state_space=", size, " visited_bytes=", size,
                  " mpi_ranks=", world.size(), "\n");
      DenseVisited visited(world, size);
      enumerate(world, options, codec, visited);
    } else {
      mancala::with_ygm_state_codec(options.game, [&](const auto &codec) {
        using Codec = std::decay_t<decltype(codec)>;
        SparseVisited<typename Codec::Key> visited(world);
        enumerate(world, options, codec, visited);
      });
    }
  } catch (const std::exception &error) {
    std::cerr << "Rank " << world.rank() << ": " << error.what() << '\n';
    MPI_Abort(world.get_mpi_comm(), EXIT_FAILURE);
    return EXIT_FAILURE;
  }
}
