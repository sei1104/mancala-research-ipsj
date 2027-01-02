#include "../mpi_search_resources.hpp"
#include "../mpi_search_timing.hpp"
#include "mancala_basic_dense_key.hpp"
#include "mancala_basic_result.hpp"
#include "mancala_basic_wide_key.hpp"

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
    "Usage: mancala_basic_ygm M N [--experiment NAME] "
    "[--visited dense|sparse] [--metrics] [--dump-states PREFIX]\n";

struct Options {
  mancala::Options game;
  bool metrics = false;
  std::string dump_prefix;
  bool sparse = false;
};

Options parse_options(int argc, char *argv[]) {
  Options options{mancala::parse_board(argc, argv), false, {}};
  bool visited_set = false;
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
    if (flag == "--visited" && !visited_set && (value == "dense" || value == "sparse")) {
      options.sparse = value == "sparse";
      visited_set = true;
    } else if (flag == "--dump-states" && !value.empty() && !value.starts_with("--")) {
      options.dump_prefix = value;
    } else {
      throw std::invalid_argument("Invalid option or value for " + std::string(flag));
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
  search_report::PhaseTimer timer;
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
    search_report::PhaseTimer::Scope phase(timer, timer.times.duplicate_detection);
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
  search_report::PhaseTimer timer;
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
          search_report::PhaseTimer::Scope phase(
              target->timer, target->timer.times.duplicate_detection);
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
               Visited &visited, double setup_started) {
  using Key = typename Codec::Key;
  auto &timer = visited.timer;
  auto &times = timer.times;
  const search_report::TimedCodec<Codec> timed_codec{codec, timer};
  const MPI_Comm mpi_comm = world.get_mpi_comm();
  const int rank = world.rank();
  mancala::SuccessorGenerator successors(options.game.pits, timed_codec);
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
  std::uint64_t discovery_same_node = 0;
  std::uint64_t discovery_other_node = 0;
  double layer_sync_seconds = 0;
  std::vector<search_report::LayerSample> layer_samples;

  world.cf_barrier();
  world.stats_reset();
  const double started = MPI_Wtime();
  times = {}; // Exclude construction of the initial key.
  times.initialization = started - setup_started;
  {
    search_report::PhaseTimer::Scope phase(timer, times.communication);
    if (visited.owner(initial) == rank) {
      visited.discover(initial, rank);
    }
  }
  {
    search_report::PhaseTimer::Scope phase(timer, times.synchronization);
    world.barrier();
  }
  current.swap(visited.next);

  for (;;) {
    if (options.metrics && world.rank0()) {
      std::clog << "depth=" << depth << " frontier=" << width << '\n';
    }
    const std::uint64_t layer_frontier = width;
    const double layer_started = MPI_Wtime();
    std::uint64_t layer_same_rank = 0;
    std::uint64_t layer_same_node = 0;
    std::uint64_t layer_other_node = 0;
    {
      search_report::PhaseTimer::Scope phase(timer, times.state_generation);
      for (const auto &state : current) {
        const bool has_legal_move = successors.expand(
            Visited::key(state),
            [&](const Key &candidate, bool extra_turn) {
              ++edges;
              extra_turn_edges += extra_turn;
              const int destination = visited.owner(candidate);
              if (destination == rank) {
                ++same_rank;
                ++layer_same_rank;
              } else {
                const bool is_local = world.layout().is_local(destination);
                same_node += is_local;
                other_node += !is_local;
                if (is_local) {
                  ++layer_same_node;
                  ++discovery_same_node;
                } else {
                  ++layer_other_node;
                  ++discovery_other_node;
                }
              }
              search_report::PhaseTimer::Scope dispatch(timer, times.communication);
              visited.discover(candidate, destination);
            });
        terminals += !has_legal_move;
      }
    }

    // A rank with an empty current layer can still receive new states.
    const double sync_started = MPI_Wtime();
    {
      search_report::PhaseTimer::Scope phase(timer, times.synchronization);
      world.barrier();
      const std::uint64_t local_width = visited.next.size();
      MPI_Allreduce(&local_width, &width, 1, MPI_UINT64_T, MPI_SUM, mpi_comm);
    }
    const double layer_finished = MPI_Wtime();
    const double layer_sync = layer_finished - sync_started;
    layer_sync_seconds += layer_sync;

    search_report::LayerSample sample{};
    sample.frontier = layer_frontier;
    sample.layer_seconds = layer_finished - layer_started;
    sample.sync_seconds = layer_sync;
    sample.candidates_same_rank = layer_same_rank;
    sample.candidates_same_node = layer_same_node;
    sample.candidates_other_node = layer_other_node;
    layer_samples.push_back(sample);

    if (width == 0) {
      break;
    }
    current.swap(visited.next);
    visited.next.clear();
    ++depth;
  }
  const double local_elapsed = MPI_Wtime() - started;
  const auto &ygm_stats = world.stats();

  const std::array<std::uint64_t, 4> counts{visited.count(), edges,
                                          extra_turn_edges, terminals};
  std::array<std::uint64_t, 4> total{};
  double elapsed = 0;
  MPI_Reduce(counts.data(), total.data(), counts.size(), MPI_UINT64_T, MPI_SUM,
             0, mpi_comm);
  MPI_Reduce(&local_elapsed, &elapsed, 1, MPI_DOUBLE, MPI_MAX, 0, mpi_comm);

  if (!options.dump_prefix.empty()) {
    const double dump_started = MPI_Wtime();
    dump_states(options.dump_prefix, rank, visited, options.game.pits,
                codec);
    times.io = MPI_Wtime() - dump_started;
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

  // Gather one layer sample per rank for each depth. Every rank processes the
  // same sequence of BFS layers because termination uses the global width.
  const std::size_t layer_count = layer_samples.size();
  std::vector<search_report::LayerSample> all_layer_samples;
  if (world.rank0()) {
    all_layer_samples.resize(layer_count *
                             static_cast<std::size_t>(world.size()));
  }
  const int layer_bytes =
      static_cast<int>(layer_count * sizeof(search_report::LayerSample));
  MPI_Gather(layer_samples.data(), layer_bytes, MPI_BYTE,
             world.rank0() ? all_layer_samples.data() : nullptr, layer_bytes,
             MPI_BYTE, 0, mpi_comm);
  std::vector<search_report::LayerMetrics> layers;
  if (world.rank0()) {
    layers.resize(layer_count);
    for (std::size_t d = 0; d < layer_count; ++d) {
      search_report::LayerMetrics layer{};
      layer.depth = d;
      layer.frontier = all_layer_samples[d].frontier;
      for (int r = 0; r < world.size(); ++r) {
        const auto &sample =
            all_layer_samples[static_cast<std::size_t>(r) * layer_count + d];
        layer.layer_seconds_max =
            std::max(layer.layer_seconds_max, sample.layer_seconds);
        layer.expansion_seconds_max = std::max(
            layer.expansion_seconds_max, sample.layer_seconds - sample.sync_seconds);
        layer.sync_seconds_max =
            std::max(layer.sync_seconds_max, sample.sync_seconds);
        layer.candidates_same_rank += sample.candidates_same_rank;
        layer.candidates_same_node += sample.candidates_same_node;
        layer.candidates_other_node += sample.candidates_other_node;
      }
      layers[d] = layer;
    }
  }

  search_report::RankMetrics local_metrics{};
  local_metrics.phases = times;
  local_metrics.phases.measured = true;
  local_metrics.phases.other = std::max(0.0, local_elapsed - times.state_generation -
      times.encoding - times.duplicate_detection - times.communication - times.synchronization);
  local_metrics.rank = rank;
  local_metrics.node_id = world.layout().node_id();
  local_metrics.local_rank = world.layout().local_id();
  local_metrics.expanded_states = visited.count();
  local_metrics.peak_rss_bytes = search_report::peak_rss_bytes();
  local_metrics.candidates_same_rank = same_rank;
  local_metrics.candidates_same_node = same_node;
  local_metrics.candidates_other_node = other_node;
  local_metrics.discovery_messages_same_node = discovery_same_node;
  local_metrics.discovery_messages_other_node = discovery_other_node;
  local_metrics.ygm_async_count = ygm_stats.get_async_count();
  local_metrics.ygm_rpc_count = ygm_stats.get_rpc_count();
  local_metrics.ygm_route_count = ygm_stats.get_route_count();
  local_metrics.ygm_isend_count = ygm_stats.get_isend_count();
  local_metrics.ygm_isend_bytes = ygm_stats.get_isend_bytes();
  local_metrics.ygm_irecv_count = ygm_stats.get_irecv_count();
  local_metrics.ygm_irecv_bytes = ygm_stats.get_irecv_bytes();
  local_metrics.ygm_iallreduce_count = ygm_stats.get_iallreduce_count();
  local_metrics.elapsed_seconds = local_elapsed;
  local_metrics.layer_sync_seconds = layer_sync_seconds;
  local_metrics.waitsome_isend_irecv_seconds =
      ygm_stats.get_waitsome_isend_irecv_time();
  local_metrics.waitsome_iallreduce_seconds =
      ygm_stats.get_waitsome_iallreduce_time();
  const auto ranks = search_report::gather_rank_metrics(world, local_metrics);

  if (world.rank0()) {
    const auto [states, all_edges, all_extra_turns, all_terminals] = total;
    search_report::ReportData data;
    data.ranks = ranks;
    data.layers = std::move(layers);
    data.elapsed_scope =
        "YGM search from the post-setup barrier before the initial state "
        "through the end of BFS, maximum over ranks; setup and state output "
        "excluded";
    data.timing_clock = "MPI_Wtime";
    if (!options.dump_prefix.empty()) {
      data.artifacts.push_back(
          {"state_dump", options.dump_prefix + ".rank*.txt",
           "Per-rank reachable states, one state per line"});
    }
    mancala::report_bfs_result(
        options.game, "mancala_basic_ygm", resources,
        {states, all_edges, all_extra_turns, all_terminals, depth, elapsed},
        {!options.dump_prefix.empty(), options.metrics}, data);
  }
}

} // namespace

int main(int argc, char *argv[]) {
  search_report::begin(argc, argv);
  ygm::comm world(&argc, &argv);
  const double setup_started = MPI_Wtime();
  if (argc == 2 && std::string_view(argv[1]) == "--help") {
    if (world.rank0()) {
      std::cout << usage;
    }
    return 0;
  }

  Options options{};
  try {
    search_report::parse_experiment(argc, argv);
    options = parse_options(argc, argv);
  } catch (const std::invalid_argument &error) {
    if (world.rank0()) {
      std::cerr << error.what() << '\n' << usage;
    }
    return 2;
  }

  try {
    if (!options.sparse) {
      const mancala::DenseStateCodec codec(options.game);
      const auto size = codec.state_space_size();
      world.cerr0("[setup] visited=dense state_space=", size, " visited_bytes=", size,
                  " mpi_ranks=", world.size(), "\n");
      DenseVisited visited(world, size);
      enumerate(world, options, codec, visited, setup_started);
    } else {
      world.cerr0("[setup] visited=sparse\n");
      mancala::with_ygm_state_codec(options.game, [&](const auto &codec) {
        using Codec = std::decay_t<decltype(codec)>;
        SparseVisited<typename Codec::Key> visited(world);
        enumerate(world, options, codec, visited, setup_started);
      });
    }
  } catch (const std::exception &error) {
    std::cerr << "Rank " << world.rank() << ": " << error.what() << '\n';
    MPI_Abort(world.get_mpi_comm(), EXIT_FAILURE);
    return EXIT_FAILURE;
  }
}
