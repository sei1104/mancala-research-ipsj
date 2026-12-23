#pragma once

#include "search_report.hpp"

#include <array>
#include <string>
#include <vector>

#include <mpi.h>
#include <ygm/comm.hpp>

namespace search_report {

inline Resources mpi_resources(const ygm::comm &world) {
  const auto local_peak = peak_rss_bytes();
  Resources resources{world.size(), 0, 0, 0, {}, {}, "", ygm::ygm_version};
  const MPI_Comm comm = world.get_mpi_comm();
  MPI_Reduce(&local_peak, &resources.sum_peak_rss_bytes, 1, MPI_UINT64_T,
             MPI_SUM, 0, comm);
  MPI_Reduce(&local_peak, &resources.max_peak_rss_bytes, 1, MPI_UINT64_T,
             MPI_MAX, 0, comm);

  constexpr int name_capacity = MPI_MAX_PROCESSOR_NAME;
  std::array<char, name_capacity> local_name{};
  int name_length = 0;
  MPI_Get_processor_name(local_name.data(), &name_length);

  std::vector<char> rank_names;
  if (world.rank0()) {
    rank_names.resize(static_cast<std::size_t>(world.size()) * name_capacity);
  }
  MPI_Gather(local_name.data(), name_capacity, MPI_CHAR,
             rank_names.data(), name_capacity, MPI_CHAR, 0, comm);
  if (world.rank0()) {
    resources.rank_hostnames.reserve(static_cast<std::size_t>(world.size()));
    for (std::size_t offset = 0; offset < rank_names.size();
         offset += name_capacity) {
      resources.rank_hostnames.emplace_back(
          report_hostname(rank_names.data() + offset));
    }
  }

  // Rank 0 and the first rank in each shared-memory group form this communicator.
  MPI_Comm node_leaders = MPI_COMM_NULL;
  const int color = world.layout().local_id() == 0 ? 0 : MPI_UNDEFINED;
  MPI_Comm_split(comm, color, world.rank(), &node_leaders);
  if (node_leaders != MPI_COMM_NULL) {
    MPI_Comm_size(node_leaders, &resources.nodes);
    std::vector<char> names;
    if (world.rank0()) {
      names.resize(static_cast<std::size_t>(resources.nodes) * name_capacity);
    }
    MPI_Gather(local_name.data(), name_capacity, MPI_CHAR, names.data(),
               name_capacity, MPI_CHAR, 0, node_leaders);
    MPI_Comm_free(&node_leaders);
    for (std::size_t offset = 0; offset < names.size();
         offset += name_capacity) {
      resources.hostnames.emplace_back(report_hostname(names.data() + offset));
    }
  }

  if (world.rank0()) {
    int version_length = 0;
    std::array<char, MPI_MAX_LIBRARY_VERSION_STRING> version{};
    MPI_Get_library_version(version.data(), &version_length);
    resources.mpi_version.assign(version.data(),
                                 static_cast<std::size_t>(version_length));
    const auto null_terminator = resources.mpi_version.find('\0');
    if (null_terminator != std::string::npos) {
      resources.mpi_version.resize(null_terminator);
    }
    while (!resources.mpi_version.empty() &&
           (resources.mpi_version.back() == '\n' ||
            resources.mpi_version.back() == ' ')) {
      resources.mpi_version.pop_back();
    }
  }
  return resources;
}

// Gather one fixed-size record per rank onto rank 0.
inline std::vector<RankMetrics> gather_rank_metrics(
    const ygm::comm &world, const RankMetrics &local_metrics) {
  RankMetrics local = local_metrics;
  std::vector<RankMetrics> all;
  if (world.rank0()) {
    all.resize(static_cast<std::size_t>(world.size()));
  }
  MPI_Gather(&local, sizeof(RankMetrics), MPI_BYTE,
             world.rank0() ? all.data() : nullptr, sizeof(RankMetrics),
             MPI_BYTE, 0, world.get_mpi_comm());
  return all;
}

} // namespace search_report
