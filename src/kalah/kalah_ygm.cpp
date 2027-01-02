#include "../mpi_search_resources.hpp"
#include "../mpi_search_timing.hpp"
#include "kalah_bfs.hpp"
#include "kalah_dense_key.hpp"

#include <array>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <cereal/types/array.hpp>
#include <cereal/types/vector.hpp>
#include <mpi.h>
#include <ygm/comm.hpp>
#include <ygm/container/array.hpp>

namespace {

constexpr std::string_view usage =
    "Usage: kalah_ygm M N [--experiment NAME] [--visited dense|sparse] [--metrics] [--dump-states PREFIX]\n";

template <typename Codec> class SparseVisited {
public:
  using Key = typename Codec::Key;
  using FrontierEntry = const Key *;
  search_report::PhaseTimer timer;
  std::vector<FrontierEntry> next;

  explicit SparseVisited(ygm::comm &world)
      : world_(world), self_(world.make_ygm_ptr(*this)) {}

  int owner(const Key &key) const {
    return static_cast<int>(typename Codec::Hash{}(key) % world_.size());
  }

  void discover(const Key &key) {
    const int destination = owner(key);
    if (destination == world_.rank()) {
      insert(key);
    } else {
      world_.async(destination,
                   [](ygm::ygm_ptr<SparseVisited> target, const Key &candidate) {
                     target->insert(candidate);
                   },
                   self_, key);
    }
  }

  static const Key &key(FrontierEntry entry) { return *entry; }
  std::uint64_t count() const { return visited_.size(); }

  template <typename Visit> void for_each(Visit visit) {
    for (const Key &key : visited_) {
      visit(key);
    }
  }

private:
  void insert(const Key &key) {
    search_report::PhaseTimer::Scope phase(timer, timer.times.duplicate_detection);
    const auto [position, inserted] = visited_.insert(key);
    if (inserted) {
      // Rehashing preserves pointers to stored keys.
      next.push_back(&*position);
    }
  }

  kalah::StateSet<Codec> visited_;
  ygm::comm &world_;
  ygm::ygm_ptr<SparseVisited> self_;
};

class DenseVisited {
public:
  using Key = kalah::DenseStateCodec::Key;
  using FrontierEntry = Key;
  search_report::PhaseTimer timer;
  std::vector<FrontierEntry> next;

  DenseVisited(ygm::comm &world, Key size)
      : visited_(world, Key{0}), self_(world.make_ygm_ptr(*this)) {
    visited_.resize(size);
  }

  int owner(Key key) const { return visited_.partitioner.owner(key); }

  void discover(Key key) {
    visited_.async_visit(
        key,
        [](Key id, std::uint8_t &seen, ygm::ygm_ptr<DenseVisited> target) {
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

  static Key key(FrontierEntry entry) { return entry; }
  std::uint64_t count() const { return count_; }

  template <typename Visit> void for_each(Visit visit) {
    visited_.local_for_all([&](Key id, const std::uint8_t &seen) {
      if (seen != 0) {
        visit(id);
      }
    });
  }

private:
  ygm::container::array<std::uint8_t, Key> visited_;
  ygm::ygm_ptr<DenseVisited> self_;
  std::uint64_t count_ = 0;
};

template <typename Codec, typename Visited>
void enumerate(ygm::comm &world, const kalah::BfsOptions &options,
               const Codec &codec, Visited &visited, double setup_started) {
  using Key = typename Codec::Key;
  auto &timer = visited.timer;
  auto &times = timer.times;
  const search_report::TimedCodec<Codec> timed_codec{codec, timer};
  const MPI_Comm mpi_comm = world.get_mpi_comm();
  const int rank = world.rank();
  kalah::CodedSuccessors successors(options.setup, timed_codec);
  const Key initial = successors.initial();
  std::vector<typename Visited::FrontierEntry> current;
  kalah::BfsCounts counts;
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
      visited.discover(initial);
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
      for (const auto &entry : current) {
        successors.expand(Visited::key(entry), counts, [&](const Key &candidate) {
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
          visited.discover(candidate);
        });
      }
    }

    // Finish in-flight discoveries before checking all next-layer sizes.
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
  const std::array<std::uint64_t, 6> local_totals{
      visited.count(), counts.edges, counts.extra_turn_edges,
      counts.south_wins, counts.north_wins, counts.draws};
  std::array<std::uint64_t, 6> totals{};
  double elapsed = 0;
  MPI_Reduce(local_totals.data(), totals.data(), totals.size(), MPI_UINT64_T,
             MPI_SUM, 0, mpi_comm);
  MPI_Reduce(&local_elapsed, &elapsed, 1, MPI_DOUBLE, MPI_MAX, 0, mpi_comm);

  if (!options.dump_prefix.empty()) {
    const double dump_started = MPI_Wtime();
    kalah::dump_states(options.dump_prefix + ".rank" + std::to_string(rank) +
                           ".txt",
                       options.setup, codec,
                       [&](auto visit) { visited.for_each(visit); });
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
    const auto [states, edges, extra_turns, south, north, draws] = totals;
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
    kalah::report_bfs_result(options, "kalah_ygm", resources,
                             {edges, extra_turns, south, north, draws}, states,
                             depth, elapsed, data);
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

  try {
    search_report::parse_experiment(argc, argv);
    const auto options = kalah::parse_bfs_options(argc, argv, /*ygm_options=*/true);
    if (!options.sparse) {
      const auto table_size = kalah::DenseStateCodec::table_size(options.setup);
      world.cerr0("[setup] visited=dense visited_bytes=", table_size, "\n");
      const kalah::DenseStateCodec codec(options.setup);
      DenseVisited visited(world, table_size);
      enumerate(world, options, codec, visited, setup_started);
    } else {
      world.cerr0("[setup] visited=sparse\n");
      kalah::with_sparse_codec(options.setup, [&](const auto &codec) {
        using Codec = std::decay_t<decltype(codec)>;
        SparseVisited<Codec> visited(world);
        enumerate(world, options, codec, visited, setup_started);
      });
    }
  } catch (const std::invalid_argument &error) {
    if (world.rank0()) {
      std::cerr << error.what() << '\n' << usage;
    }
    return 2;
  } catch (const std::exception &error) {
    std::cerr << "Rank " << world.rank() << ": " << error.what() << '\n';
    MPI_Abort(world.get_mpi_comm(), EXIT_FAILURE);
    return EXIT_FAILURE;
  }
}
