#include "../mpi_search_resources.hpp"
#include "kalah_bfs.hpp"
#include "kalah_dense_key.hpp"

#include <array>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include <cereal/types/array.hpp>
#include <cereal/types/vector.hpp>
#include <mpi.h>
#include <ygm/comm.hpp>
#include <ygm/container/array.hpp>

namespace {

constexpr std::string_view usage = "Usage: kalah_ygm M N [--dump-states PREFIX]\n";

template <typename Codec> class SparseVisited {
public:
  using Key = typename Codec::Key;
  using FrontierEntry = const Key *;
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
               const Codec &codec, Visited &visited) {
  using Key = typename Codec::Key;
  const MPI_Comm mpi_comm = world.get_mpi_comm();
  const int rank = world.rank();
  kalah::CodedSuccessors successors(options.setup, codec);
  const Key initial = successors.initial();
  std::vector<typename Visited::FrontierEntry> current;
  kalah::BfsCounts counts;
  std::uint64_t depth = 0;

  world.cf_barrier();
  const double started = MPI_Wtime();
  if (visited.owner(initial) == rank) {
    visited.discover(initial);
  }
  world.barrier();
  current.swap(visited.next);

  for (;;) {
    for (const auto &entry : current) {
      successors.expand(Visited::key(entry), counts, [&](const Key &candidate) {
        visited.discover(candidate);
      });
    }

    // Finish in-flight discoveries before checking all next-layer sizes.
    world.barrier();
    const std::uint64_t local_width = visited.next.size();
    std::uint64_t width = 0;
    MPI_Allreduce(&local_width, &width, 1, MPI_UINT64_T, MPI_SUM, mpi_comm);
    if (width == 0) {
      break;
    }
    current.swap(visited.next);
    visited.next.clear();
    ++depth;
  }
  const double local_elapsed = MPI_Wtime() - started;
  const std::array<std::uint64_t, 6> local_totals{
      visited.count(), counts.edges, counts.extra_turn_edges,
      counts.south_wins, counts.north_wins, counts.draws};
  std::array<std::uint64_t, 6> totals{};
  double elapsed = 0;
  MPI_Reduce(local_totals.data(), totals.data(), totals.size(), MPI_UINT64_T,
             MPI_SUM, 0, mpi_comm);
  MPI_Reduce(&local_elapsed, &elapsed, 1, MPI_DOUBLE, MPI_MAX, 0, mpi_comm);

  if (!options.dump_prefix.empty()) {
    kalah::dump_states(options.dump_prefix + ".rank" + std::to_string(rank) +
                           ".txt",
                       options.setup, codec,
                       [&](auto visit) { visited.for_each(visit); });
    world.cf_barrier();
  }
  const auto resources = search_report::mpi_resources(world);
  if (world.rank0()) {
    const auto [states, edges, extra_turns, south, north, draws] = totals;
    kalah::report_bfs_result(options, "kalah_ygm", resources,
                             {edges, extra_turns, south, north, draws}, states,
                             depth, elapsed);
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

  try {
    const auto options = kalah::parse_bfs_options(argc, argv);
    const auto table_size = kalah::DenseStateCodec::table_size(options.setup);
    if (table_size != 0) {
      world.cerr0("[setup] visited=dense visited_bytes=", table_size, "\n");
      const kalah::DenseStateCodec codec(options.setup);
      DenseVisited visited(world, table_size);
      enumerate(world, options, codec, visited);
    } else {
      world.cerr0("[setup] visited=sparse\n");
      kalah::with_sparse_codec(options.setup, [&](const auto &codec) {
        using Codec = std::decay_t<decltype(codec)>;
        SparseVisited<Codec> visited(world);
        enumerate(world, options, codec, visited);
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
