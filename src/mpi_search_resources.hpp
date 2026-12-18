#pragma once

#include "search_report.hpp"

#include <array>

#include <mpi.h>
#include <ygm/comm.hpp>

namespace search_report {

inline Resources mpi_resources(const ygm::comm &world) {
  const auto local_peak = peak_rss_bytes();
  const std::array<std::uint64_t, 2> local{local_peak,
                                           world.layout().local_id() == 0};
  std::array<std::uint64_t, 2> total{};
  std::uint64_t max_peak = 0;
  const MPI_Comm comm = world.get_mpi_comm();
  MPI_Reduce(local.data(), total.data(), local.size(), MPI_UINT64_T, MPI_SUM, 0,
             comm);
  MPI_Reduce(&local_peak, &max_peak, 1, MPI_UINT64_T, MPI_MAX, 0, comm);
  return {world.size(), static_cast<int>(total[1]), max_peak, total[0]};
}

} // namespace search_report
