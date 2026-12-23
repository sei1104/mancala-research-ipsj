#pragma once

#include "search_report.hpp"

#include <array>

#include <mpi.h>
#include <ygm/comm.hpp>

namespace search_report {

inline Resources mpi_resources(const ygm::comm &world) {
  const auto local_peak = peak_rss_bytes();
  Resources resources{world.size(), 0, 0, 0, {}};
  const MPI_Comm comm = world.get_mpi_comm();
  MPI_Reduce(&local_peak, &resources.sum_peak_rss_bytes, 1, MPI_UINT64_T,
             MPI_SUM, 0, comm);
  MPI_Reduce(&local_peak, &resources.max_peak_rss_bytes, 1, MPI_UINT64_T,
             MPI_MAX, 0, comm);

  // Rank 0 and the first rank in each shared-memory group form this communicator.
  MPI_Comm node_leaders = MPI_COMM_NULL;
  const int color = world.layout().local_id() == 0 ? 0 : MPI_UNDEFINED;
  MPI_Comm_split(comm, color, world.rank(), &node_leaders);
  if (node_leaders != MPI_COMM_NULL) {
    MPI_Comm_size(node_leaders, &resources.nodes);
    constexpr int name_capacity = MPI_MAX_PROCESSOR_NAME;
    std::array<char, name_capacity> name{};
    int length = 0;
    MPI_Get_processor_name(name.data(), &length);
    std::vector<char> names;
    if (world.rank0()) {
      names.resize(static_cast<std::size_t>(resources.nodes) * name_capacity);
    }
    MPI_Gather(name.data(), name_capacity, MPI_CHAR, names.data(),
               name_capacity, MPI_CHAR, 0, node_leaders);
    MPI_Comm_free(&node_leaders);
    for (std::size_t offset = 0; offset < names.size(); offset += name_capacity) {
      resources.hostnames.emplace_back(names.data() + offset);
    }
  }
  return resources;
}

} // namespace search_report
