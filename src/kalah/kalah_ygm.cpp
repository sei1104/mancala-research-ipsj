#include "../mpi_search_resources.hpp"
#include "kalah_bfs.hpp"

#include <array>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include <cereal/types/vector.hpp>
#include <mpi.h>
#include <ygm/comm.hpp>

namespace kalah {

template <typename Archive>
void serialize(Archive &archive, State &state) {
  archive(state.cells, state.turn);
}

} // namespace kalah

namespace {

using kalah::State;
using kalah::Turn;

constexpr std::string_view usage = "Usage: kalah_ygm M N [--dump-states PREFIX]\n";

struct LocalSearch {
  kalah::StateSet visited;
  std::vector<const State *> next;

  void discover(const State &state) {
    const auto [position, inserted] = visited.insert(state);
    if (inserted) {
      // Rehashing preserves pointers to stored states.
      next.push_back(&*position);
    }
  }
};

int owner(const State &state, int ranks) {
  const auto hash = kalah::StateHash{}(state);
  // The total stone count is fixed, so mix higher bits into the low bits.
  return static_cast<int>((hash ^ (hash >> 16)) % ranks);
}

void enumerate(ygm::comm &world, const kalah::BfsOptions &options) {
  const MPI_Comm mpi_comm = world.get_mpi_comm();
  const int rank = world.rank();
  const int ranks = world.size();
  LocalSearch local;
  const auto local_ptr = world.make_ygm_ptr(local);
  kalah::SuccessorGenerator successors(options.setup.pits);
  const State initial = kalah::initial_state(options.setup);
  std::vector<const State *> current;
  kalah::BfsCounts counts;
  std::uint64_t depth = 0;

  world.cf_barrier();
  const double started = MPI_Wtime();
  if (owner(initial, ranks) == rank) {
    local.discover(initial);
    current.swap(local.next);
  }

  for (;;) {
    for (const State *state : current) {
      if (state->turn == Turn::finished) {
        counts.record_terminal(*state, options.setup.pits);
        continue;
      }
      successors.expand(*state, [&](std::size_t, const State &candidate) {
        ++counts.edges;
        counts.extra_turn_edges += candidate.turn == state->turn;
        const int destination = owner(candidate, ranks);
        if (destination == rank) {
          local.discover(candidate);
        } else {
          world.async(
              destination,
              [](ygm::ygm_ptr<LocalSearch> target, const State &state) {
                target->discover(state);
              },
              local_ptr, candidate);
        }
      });
    }

    // Finish in-flight discoveries before checking all next-layer sizes.
    world.barrier();
    const std::uint64_t local_width = local.next.size();
    std::uint64_t width = 0;
    MPI_Allreduce(&local_width, &width, 1, MPI_UINT64_T, MPI_SUM, mpi_comm);
    if (width == 0) {
      break;
    }
    current.swap(local.next);
    local.next.clear();
    ++depth;
  }
  const double local_elapsed = MPI_Wtime() - started;
  const std::array<std::uint64_t, 6> local_totals{
      local.visited.size(), counts.edges, counts.extra_turn_edges,
      counts.south_wins, counts.north_wins, counts.draws};
  std::array<std::uint64_t, 6> totals{};
  double elapsed = 0;
  MPI_Reduce(local_totals.data(), totals.data(), totals.size(), MPI_UINT64_T,
             MPI_SUM, 0, mpi_comm);
  MPI_Reduce(&local_elapsed, &elapsed, 1, MPI_DOUBLE, MPI_MAX, 0, mpi_comm);

  if (!options.dump_prefix.empty()) {
    kalah::dump_states(options.dump_prefix + ".rank" + std::to_string(rank) +
                           ".txt",
                       local.visited);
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
    enumerate(world, options);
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
