#pragma once

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <sys/resource.h>
#include <sys/utsname.h>
#include <unistd.h>

namespace search_report {

constexpr int schema_version = 2;

struct Board {
  std::size_t pits;
  std::uint32_t stones;
  std::string_view game;
  std::string_view rule;
  std::string_view rule_suffix;
};

struct Resources {
  int ranks;
  int nodes;
  std::uint64_t max_peak_rss_bytes;
  std::uint64_t sum_peak_rss_bytes;
  // Host names of the nodes that actually executed ranks (one entry per node).
  std::vector<std::string> hostnames;
  // Host name of every global rank, indexed by MPI rank.
  std::vector<std::string> rank_hostnames;
  std::string mpi_version;
  std::string ygm_version;
};

struct OutputOptions {
  bool dump_states = false;
  bool metrics = false;
};

// A value that is written into the JSON "result" object. The value is stored
// as an already-formatted JSON literal (see the typed field helpers below).
struct Field {
  std::string name;
  std::string json_value;
};

struct PhaseTimes {
  bool measured = false;
  double initialization = 0;
  double state_generation = 0;
  double encoding = 0;
  double duplicate_detection = 0;
  double communication = 0;
  double synchronization = 0;
  double other = 0;
  double io = 0;
};

struct RankMetrics {
  PhaseTimes phases{};
  int rank = 0;
  int node_id = 0;
  int local_rank = 0;
  std::uint64_t expanded_states = 0;
  std::uint64_t peak_rss_bytes = 0;
  std::uint64_t candidates_same_rank = 0;
  std::uint64_t candidates_same_node = 0;
  std::uint64_t candidates_other_node = 0;
  std::uint64_t discovery_messages_same_node = 0;
  std::uint64_t discovery_messages_other_node = 0;
  std::uint64_t ygm_async_count = 0;
  std::uint64_t ygm_rpc_count = 0;
  std::uint64_t ygm_route_count = 0;
  std::uint64_t ygm_isend_count = 0;
  std::uint64_t ygm_isend_bytes = 0;
  std::uint64_t ygm_irecv_count = 0;
  std::uint64_t ygm_irecv_bytes = 0;
  std::uint64_t ygm_iallreduce_count = 0;
  double elapsed_seconds = 0.0;
  double layer_sync_seconds = 0.0;
  double waitsome_isend_irecv_seconds = 0.0;
  double waitsome_iallreduce_seconds = 0.0;
};

// Per-rank observation of one BFS layer. All ranks process the same sequence
// of layers, so this is gathered with a fixed-size MPI_Gather.
struct LayerSample {
  std::uint64_t frontier = 0;
  double layer_seconds = 0.0;
  double sync_seconds = 0.0;
  std::uint64_t candidates_same_rank = 0;
  std::uint64_t candidates_same_node = 0;
  std::uint64_t candidates_other_node = 0;
};

// Global summary of one BFS layer in the layers array.
struct LayerMetrics {
  std::uint64_t depth = 0;
  std::uint64_t frontier = 0;
  double layer_seconds_max = 0.0;
  double expansion_seconds_max = 0.0;
  double sync_seconds_max = 0.0;
  std::uint64_t candidates_same_rank = 0;
  std::uint64_t candidates_same_node = 0;
  std::uint64_t candidates_other_node = 0;
};

struct Artifact {
  std::string type;
  std::string path;
  std::string description;
};

struct ReportData {
  std::vector<RankMetrics> ranks;
  std::vector<LayerMetrics> layers;
  std::vector<Artifact> artifacts;
  std::string elapsed_scope;
  std::string timing_clock;
};

inline std::uint64_t peak_rss_bytes() {
  rusage usage{};
  if (getrusage(RUSAGE_SELF, &usage) != 0) {
    throw std::system_error(errno, std::generic_category(), "getrusage");
  }
#ifdef __APPLE__
  return usage.ru_maxrss;
#else
  return static_cast<std::uint64_t>(usage.ru_maxrss) * 1024;
#endif
}

inline std::string hostname() {
  utsname host{};
  if (uname(&host) != 0) {
    throw std::system_error(errno, std::generic_category(), "uname");
  }
  return host.nodename;
}

inline Resources sequential_resources() {
  const auto peak = peak_rss_bytes();
  const std::string host = hostname();
  return {1, 1, peak, peak, {host}, {host}, "", ""};
}

inline std::string_view report_hostname(std::string_view hostname) {
  constexpr std::string_view suffix = ".dxplactlab.com";
  auto domain_name = hostname;
  if (!domain_name.empty() && domain_name.back() == '.') {
    domain_name.remove_suffix(1);
  }
  if (domain_name.size() > suffix.size() &&
      std::equal(suffix.rbegin(), suffix.rend(), domain_name.rbegin(),
                 [](char expected, unsigned char actual) {
                   return expected == std::tolower(actual);
                 })) {
    return domain_name.substr(0, domain_name.size() - suffix.size());
  }
  return hostname;
}

inline std::string json_string(std::string_view value) {
  std::string out;
  out.reserve(value.size() + 2);
  out.push_back('"');
  for (const unsigned char ch : value) {
    switch (ch) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\b':
        out += "\\b";
        break;
      case '\f':
        out += "\\f";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (ch < 0x20) {
          char buffer[7];
          std::snprintf(buffer, sizeof(buffer), "\\u%04x",
                        static_cast<unsigned>(ch));
          out += buffer;
        } else {
          out.push_back(static_cast<char>(ch));
        }
    }
  }
  out.push_back('"');
  return out;
}

inline std::string format_double(double value) {
  if (!std::isfinite(value)) {
    return "null";
  }
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << std::setprecision(17) << value;
  return out.str();
}

inline Field uint_field(std::string name, std::uint64_t value) {
  return {std::move(name), std::to_string(value)};
}

inline Field double_field(std::string name, double value) {
  return {std::move(name), format_double(value)};
}

inline Field bool_field(std::string name, bool value) {
  return {std::move(name), value ? "true" : "false"};
}

inline Field string_field(std::string name, std::string value) {
  return {std::move(name), json_string(value)};
}

inline std::string format_jst(std::time_t time, bool filename = false) {
  // Japan Standard Time is UTC+09:00, independent of the host's time zone.
  time += 9 * 60 * 60;
  std::tm jst{};
  if (gmtime_r(&time, &jst) == nullptr) {
    throw std::runtime_error("Could not determine Japan Standard Time");
  }
  std::ostringstream out;
  out << std::put_time(&jst, filename ? "%Y-%m-%d_%H-%M-%S"
                                      : "%Y-%m-%dT%H:%M:%S+09:00");
  return out.str();
}

inline std::string &command_storage() {
  static std::string command;
  return command;
}

inline std::time_t &started_at_storage() {
  static std::time_t started_at = std::time(nullptr);
  return started_at;
}

// Capture the command line and start time. Call once at the beginning of main.
inline void begin(int argc, char **argv) {
  std::ostringstream command;
  for (int i = 0; i < argc; ++i) {
    if (i != 0) {
      command << ' ';
    }
    const std::string_view argument = argv[i];
    const bool needs_quotes =
        argument.empty() ||
        argument.find_first_of(" \t\n'\"\\$`") != std::string_view::npos;
    if (!needs_quotes) {
      command << argument;
    } else {
      command << '\'';
      for (const char ch : argument) {
        if (ch == '\'') {
          command << "'\\''";
        } else {
          command << ch;
        }
      }
      command << '\'';
    }
  }
  command_storage() = command.str();
  started_at_storage() = std::time(nullptr);
}

inline std::string env_or(const char *name, std::string fallback = {}) {
  const char *value = std::getenv(name);
  if (value != nullptr && value[0] != '\0') {
    return value;
  }
  return fallback;
}

inline std::string &experiment_code() {
  static std::string code = "default";
  return code;
}

// Capture the original command in begin() before removing the shared option.
inline void parse_experiment(int &argc, char **argv) {
  bool found = false;
  for (int i = 1; i < argc; ++i) {
    if (std::string_view(argv[i]) != "--experiment") {
      continue;
    }
    if (found || i + 1 == argc) {
      throw std::invalid_argument("Expected one --experiment NAME");
    }
    const std::string name = argv[i + 1];
    if (name.empty() || name.front() == '-' || name == "." || name == ".." ||
        name.find_first_of("/\\") != std::string::npos) {
      throw std::invalid_argument("Experiment must be a single directory name");
    }
    experiment_code() = name;
    found = true;
    std::move(argv + i + 2, argv + argc + 1, argv + i);
    argc -= 2;
    --i;
  }
}

inline std::filesystem::path results_root() {
#ifdef MANCALA_SOURCE_DIR
  const auto base = std::filesystem::path(MANCALA_SOURCE_DIR) / "docs" / "results";
#else
  const auto base = std::filesystem::path("docs") / "results";
#endif
  return std::filesystem::path(env_or("MANCALA_RESULTS_DIR", base.string())) /
         experiment_code();
}

inline std::string macro_or(std::string_view value) {
  return std::string(value);
}

inline std::string git_commit() {
#ifdef MANCALA_GIT_COMMIT
  return macro_or(MANCALA_GIT_COMMIT);
#else
  return "unknown";
#endif
}

inline bool git_dirty() {
#ifdef MANCALA_GIT_DIRTY
  return std::string_view(MANCALA_GIT_DIRTY) == "true";
#else
  return false;
#endif
}

inline std::string build_type() {
#ifdef MANCALA_BUILD_TYPE
  return macro_or(MANCALA_BUILD_TYPE);
#else
  return "unknown";
#endif
}

inline std::string compiler_id() {
#ifdef MANCALA_CXX_COMPILER_ID
  return macro_or(MANCALA_CXX_COMPILER_ID);
#else
  return "unknown";
#endif
}

inline std::string compiler_version() {
#ifdef MANCALA_CXX_COMPILER_VERSION
  return macro_or(MANCALA_CXX_COMPILER_VERSION);
#else
  return "unknown";
#endif
}

inline std::string cpu_model() {
  std::ifstream cpuinfo("/proc/cpuinfo");
  std::string line;
  while (std::getline(cpuinfo, line)) {
    const auto colon = line.find(':');
    if (colon == std::string::npos) {
      continue;
    }
    const auto key = line.substr(0, colon);
    if (key.find("model name") == std::string::npos &&
        key.find("Hardware") == std::string::npos) {
      continue;
    }
    auto value = line.substr(colon + 1);
    const auto first = value.find_first_not_of(" \t");
    if (first != std::string::npos) {
      return value.substr(first);
    }
  }
  return "unknown";
}

inline void write_artifacts(std::ostream &out,
                            const std::vector<Artifact> &artifacts) {
  out << "  \"artifacts\": [";
  for (std::size_t i = 0; i < artifacts.size(); ++i) {
    const auto &artifact = artifacts[i];
    out << (i == 0 ? "\n" : ",\n") << "    {\"type\": "
        << json_string(artifact.type) << ", \"path\": "
        << json_string(artifact.path) << ", \"description\": "
        << json_string(artifact.description) << "}";
  }
  if (!artifacts.empty()) {
    out << '\n' << "  ";
  }
  out << "],\n";
}

inline void write_phase_times(std::ostream &out, const PhaseTimes &times,
                              double divisor = 1) {
  if (!times.measured) {
    out << "null";
    return;
  }
  out << "{\"initialization_seconds\": " << format_double(times.initialization / divisor)
      << ", \"state_generation_seconds\": " << format_double(times.state_generation / divisor)
      << ", \"encoding_seconds\": " << format_double(times.encoding / divisor)
      << ", \"duplicate_detection_seconds\": " << format_double(times.duplicate_detection / divisor)
      << ", \"communication_seconds\": " << format_double(times.communication / divisor)
      << ", \"synchronization_seconds\": " << format_double(times.synchronization / divisor)
      << ", \"other_seconds\": " << format_double(times.other / divisor)
      << ", \"io_seconds\": " << format_double(times.io / divisor) << "}";
}

inline void write_performance(std::ostream &out,
                              const std::vector<RankMetrics> &ranks) {
  PhaseTimes sums{};
  sums.measured = !ranks.empty();
  double elapsed = 0;
  double expanded = 0;
  std::uint64_t low = ranks.empty() ? 0 : ranks.front().expanded_states;
  std::uint64_t high = 0;
  for (const auto &rank : ranks) {
    low = std::min(low, rank.expanded_states);
    high = std::max(high, rank.expanded_states);
    expanded += rank.expanded_states;
    elapsed += rank.elapsed_seconds;
    const auto &times = rank.phases;
    sums.measured &= times.measured;
    sums.initialization += times.initialization;
    sums.state_generation += times.state_generation;
    sums.encoding += times.encoding;
    sums.duplicate_detection += times.duplicate_detection;
    sums.communication += times.communication;
    sums.synchronization += times.synchronization;
    sums.other += times.other;
    sums.io += times.io;
  }
  const double mean = ranks.empty() ? 0 : expanded / ranks.size();
  out << "  \"load_imbalance\": ";
  if (ranks.empty()) {
    out << "null";
  } else {
    out << "{\"min_expanded_states\": " << low
        << ", \"max_expanded_states\": " << high
        << ", \"mean_expanded_states\": " << format_double(mean)
        << ", \"imbalance_ratio\": "
        << (mean > 0 ? format_double(high / mean) : "null") << "}";
  }
  out << ",\n  \"execution_time_breakdown\": ";
  write_phase_times(out, sums, ranks.size());
  out << ",\n  \"communication_overhead\": ";
  if (sums.measured && elapsed > 0) {
    out << "{\"overhead_percent\": "
        << format_double(100 * (sums.communication + sums.synchronization) / elapsed)
        << "}";
  } else {
    out << "null";
  }
  out << ",\n";
}

inline void write_ranks(std::ostream &out,
                         const Resources &resources,
                         const std::vector<RankMetrics> &ranks) {
  out << "  \"ranks\": [";
  for (std::size_t i = 0; i < ranks.size(); ++i) {
    const auto &rank = ranks[i];
    const std::string host =
        static_cast<std::size_t>(rank.rank) < resources.rank_hostnames.size()
            ? resources.rank_hostnames[static_cast<std::size_t>(rank.rank)]
            : std::string();
    out << (i == 0 ? "\n" : ",\n") << "    {"
        << "\"rank\": " << rank.rank << ", "
        << "\"node_id\": " << rank.node_id << ", "
        << "\"local_rank\": " << rank.local_rank << ", "
        << "\"hostname\": " << json_string(host) << ", "
        << "\"expanded_states\": " << rank.expanded_states << ", "
        << "\"peak_rss_bytes\": " << rank.peak_rss_bytes << ", "
        << "\"execution_time_breakdown\": ";
    write_phase_times(out, rank.phases);
    out << ", \"elapsed_seconds\": " << format_double(rank.elapsed_seconds)
        << ", "
        << "\"layer_sync_seconds\": "
        << format_double(rank.layer_sync_seconds) << ", "
        << "\"candidates_same_rank\": " << rank.candidates_same_rank << ", "
        << "\"candidates_same_node\": " << rank.candidates_same_node << ", "
        << "\"candidates_other_node\": " << rank.candidates_other_node << ", "
        << "\"discovery_messages_same_node\": "
        << rank.discovery_messages_same_node << ", "
        << "\"discovery_messages_other_node\": "
        << rank.discovery_messages_other_node << ", "
        << "\"ygm_async_count\": " << rank.ygm_async_count << ", "
        << "\"ygm_rpc_count\": " << rank.ygm_rpc_count << ", "
        << "\"ygm_route_count\": " << rank.ygm_route_count << ", "
        << "\"ygm_isend_count\": " << rank.ygm_isend_count << ", "
        << "\"ygm_isend_bytes\": " << rank.ygm_isend_bytes << ", "
        << "\"ygm_irecv_count\": " << rank.ygm_irecv_count << ", "
        << "\"ygm_irecv_bytes\": " << rank.ygm_irecv_bytes << ", "
        << "\"ygm_iallreduce_count\": " << rank.ygm_iallreduce_count << ", "
        << "\"waitsome_isend_irecv_seconds\": "
        << format_double(rank.waitsome_isend_irecv_seconds) << ", "
        << "\"waitsome_iallreduce_seconds\": "
        << format_double(rank.waitsome_iallreduce_seconds)
        << "}";
  }
  out << (ranks.empty() ? "" : "\n  ") << "],\n";
}

inline void write_layers(std::ostream &out,
                          const std::vector<LayerMetrics> &layers) {
  out << "  \"layers\": [";
  for (std::size_t i = 0; i < layers.size(); ++i) {
    const auto &layer = layers[i];
    out << (i == 0 ? "\n" : ",\n") << "    {"
        << "\"depth\": " << layer.depth << ", "
        << "\"frontier\": " << layer.frontier << ", "
        << "\"layer_seconds_max\": "
        << format_double(layer.layer_seconds_max) << ", "
        << "\"expansion_seconds_max\": "
        << format_double(layer.expansion_seconds_max) << ", "
        << "\"sync_seconds_max\": "
        << format_double(layer.sync_seconds_max) << ", "
        << "\"candidates_same_rank\": " << layer.candidates_same_rank << ", "
        << "\"candidates_same_node\": " << layer.candidates_same_node << ", "
        << "\"candidates_other_node\": " << layer.candidates_other_node
        << "}";
  }
  out << (layers.empty() ? "" : "\n  ") << "],\n";
}

inline void write_run_json(const std::filesystem::path &path,
                           const Board &board, std::string_view program,
                           const Resources &resources,
                           const OutputOptions &options,
                           const std::vector<Field> &result,
                           const ReportData &data,
                           std::string_view ended_at,
                           const std::string &results_root_text) {
  utsname host{};
  if (uname(&host) != 0) {
    throw std::system_error(errno, std::generic_category(), "uname");
  }
  const std::string started_at = format_jst(started_at_storage());
  const std::string scheduler = env_or("PJM_JOBID").empty()
                                    ? (env_or("PBS_JOBID").empty()
                                           ? (env_or("SLURM_JOB_ID").empty()
                                                  ? ""
                                                  : "slurm")
                                           : "pbs")
                                    : "pjm";
  std::string job_id;
  if (scheduler == "pjm") {
    job_id = env_or("PJM_JOBID");
  } else if (scheduler == "pbs") {
    job_id = env_or("PBS_JOBID");
  } else if (scheduler == "slurm") {
    job_id = env_or("SLURM_JOB_ID");
  }
  const std::string omp_threads = env_or("OMP_NUM_THREADS", "1");
  const std::string cpu_binding = env_or("MANCALA_CPU_BINDING");

  // Ranks per node, in the order of the node hostnames.
  std::vector<std::uint64_t> ranks_per_node(resources.hostnames.size(), 0);
  std::vector<std::string> rank_nodes = resources.rank_hostnames;
  for (std::size_t r = 0; r < rank_nodes.size(); ++r) {
    const auto it = std::find(resources.hostnames.begin(),
                              resources.hostnames.end(), rank_nodes[r]);
    if (it != resources.hostnames.end()) {
      ++ranks_per_node[static_cast<std::size_t>(
          std::distance(resources.hostnames.begin(), it))];
    }
  }

  std::uint64_t total_candidates_same_rank = 0;
  std::uint64_t total_candidates_same_node = 0;
  std::uint64_t total_candidates_other_node = 0;
  std::uint64_t total_discovery_same_node = 0;
  std::uint64_t total_discovery_other_node = 0;
  std::uint64_t total_async = 0;
  std::uint64_t total_rpc = 0;
  std::uint64_t total_route = 0;
  std::uint64_t total_isend = 0;
  std::uint64_t total_isend_bytes = 0;
  std::uint64_t total_irecv = 0;
  std::uint64_t total_irecv_bytes = 0;
  std::uint64_t total_iallreduce = 0;
  double max_layer_sync = 0.0;
  double max_waitsome_isend = 0.0;
  double max_waitsome_iallreduce = 0.0;
  for (const auto &rank : data.ranks) {
    total_candidates_same_rank += rank.candidates_same_rank;
    total_candidates_same_node += rank.candidates_same_node;
    total_candidates_other_node += rank.candidates_other_node;
    total_discovery_same_node += rank.discovery_messages_same_node;
    total_discovery_other_node += rank.discovery_messages_other_node;
    total_async += rank.ygm_async_count;
    total_rpc += rank.ygm_rpc_count;
    total_route += rank.ygm_route_count;
    total_isend += rank.ygm_isend_count;
    total_isend_bytes += rank.ygm_isend_bytes;
    total_irecv += rank.ygm_irecv_count;
    total_irecv_bytes += rank.ygm_irecv_bytes;
    total_iallreduce += rank.ygm_iallreduce_count;
    max_layer_sync = std::max(max_layer_sync, rank.layer_sync_seconds);
    max_waitsome_isend =
        std::max(max_waitsome_isend, rank.waitsome_isend_irecv_seconds);
    max_waitsome_iallreduce =
        std::max(max_waitsome_iallreduce, rank.waitsome_iallreduce_seconds);
  }

  std::ofstream out(path);
  if (!out) {
    throw std::runtime_error("Could not open run record: " + path.string());
  }
  out << "{\n"
      << "  \"schema_version\": " << schema_version << ",\n"
      << "  \"status\": \"completed\",\n"
      << "  \"started_at\": " << json_string(started_at) << ",\n"
      << "  \"ended_at\": " << json_string(ended_at) << ",\n"
      << "  \"program\": " << json_string(program) << ",\n"
      << "  \"board\": {\n"
      << "    \"pits\": " << board.pits << ",\n"
      << "    \"stones\": " << board.stones << ",\n"
      << "    \"game\": " << json_string(board.game) << ",\n"
      << "    \"rule\": " << json_string(board.rule) << ",\n"
      << "    \"rule_suffix\": " << json_string(board.rule_suffix) << "\n"
      << "  },\n"
      << "  \"provenance\": {\n"
      << "    \"git_commit\": " << json_string(git_commit()) << ",\n"
      << "    \"git_dirty\": " << (git_dirty() ? "true" : "false") << ",\n"
      << "    \"build_type\": " << json_string(build_type()) << ",\n"
      << "    \"compiler_id\": " << json_string(compiler_id()) << ",\n"
      << "    \"compiler_version\": " << json_string(compiler_version())
      << "\n"
      << "  },\n"
      << "  \"environment\": {\n"
      << "    \"node_count\": " << resources.nodes << ",\n"
      << "    \"rank_count\": " << resources.ranks << ",\n"
      << "    \"ranks_per_node\": [";
  for (std::size_t i = 0; i < ranks_per_node.size(); ++i) {
    if (i != 0) {
      out << ", ";
    }
    out << ranks_per_node[i];
  }
  out << "],\n"
      << "    \"node_hostnames\": [";
  for (std::size_t i = 0; i < resources.hostnames.size(); ++i) {
    if (i != 0) {
      out << ", ";
    }
    out << json_string(resources.hostnames[i]);
  }
  out << "],\n"
      << "    \"rank_hostnames\": [";
  for (std::size_t i = 0; i < resources.rank_hostnames.size(); ++i) {
    if (i != 0) {
      out << ", ";
    }
    out << json_string(resources.rank_hostnames[i]);
  }
  out << "],\n"
      << "    \"os_system\": " << json_string(host.sysname) << ",\n"
      << "    \"os_release\": " << json_string(host.release) << ",\n"
      << "    \"os_machine\": " << json_string(host.machine) << ",\n"
      << "    \"cpu_model\": " << json_string(cpu_model()) << ",\n"
      << "    \"mpi_version\": "
      << (resources.mpi_version.empty()
              ? std::string("null")
              : json_string(resources.mpi_version))
      << ",\n"
      << "    \"ygm_version\": "
      << (resources.ygm_version.empty()
              ? std::string("null")
              : json_string(resources.ygm_version))
      << "\n"
      << "  },\n"
      << "  \"launch\": {\n"
      << "    \"command\": " << json_string(command_storage()) << ",\n"
      << "    \"scheduler\": "
      << (scheduler.empty() ? std::string("null") : json_string(scheduler))
      << ",\n"
      << "    \"job_id\": "
      << (job_id.empty() ? std::string("null") : json_string(job_id))
      << ",\n"
      << "    \"threads_per_rank\": " << json_string(omp_threads) << ",\n"
      << "    \"cpu_binding\": "
      << (cpu_binding.empty() ? std::string("null") : json_string(cpu_binding))
      << "\n"
      << "  },\n"
      << "  \"output\": {\n"
      << "    \"dump_states\": " << (options.dump_states ? "true" : "false")
      << ",\n"
      << "    \"metrics\": " << (options.metrics ? "true" : "false") << "\n"
      << "  },\n"
      << "  \"measurement\": {\n"
      << "    \"elapsed_scope\": " << json_string(data.elapsed_scope) << ",\n"
      << "    \"timing_clock\": " << json_string(data.timing_clock) << "\n"
      << "  },\n"
      << "  \"result\": {";
  for (std::size_t i = 0; i < result.size(); ++i) {
    out << (i == 0 ? "\n" : ",\n") << "    "
        << json_string(result[i].name) << ": " << result[i].json_value;
  }
  if (!result.empty()) {
    out << '\n' << "  ";
  }
  out << "},\n"
      << "  \"memory\": {\n"
      << "    \"max_rank_peak_rss_bytes\": "
      << resources.max_peak_rss_bytes << ",\n"
      << "    \"sum_rank_peak_rss_bytes\": "
      << resources.sum_peak_rss_bytes << "\n"
      << "  },\n";
  write_performance(out, data.ranks);
  out << "  \"communication\": {\n"
      << "    \"candidates_same_rank\": " << total_candidates_same_rank
      << ",\n"
      << "    \"candidates_same_node\": " << total_candidates_same_node
      << ",\n"
      << "    \"candidates_other_node\": " << total_candidates_other_node
      << ",\n"
      << "    \"discovery_messages_same_node\": "
      << total_discovery_same_node << ",\n"
      << "    \"discovery_messages_other_node\": "
      << total_discovery_other_node << ",\n"
      << "    \"ygm_async_count\": " << total_async << ",\n"
      << "    \"ygm_rpc_count\": " << total_rpc << ",\n"
      << "    \"ygm_route_count\": " << total_route << ",\n"
      << "    \"ygm_isend_count\": " << total_isend << ",\n"
      << "    \"ygm_isend_bytes\": " << total_isend_bytes << ",\n"
      << "    \"ygm_irecv_count\": " << total_irecv << ",\n"
      << "    \"ygm_irecv_bytes\": " << total_irecv_bytes << ",\n"
      << "    \"ygm_iallreduce_count\": " << total_iallreduce << ",\n"
      << "    \"layer_sync_seconds_max\": " << format_double(max_layer_sync)
      << ",\n"
      << "    \"waitsome_isend_irecv_seconds_max\": "
      << format_double(max_waitsome_isend) << ",\n"
      << "    \"waitsome_iallreduce_seconds_max\": "
      << format_double(max_waitsome_iallreduce) << "\n"
      << "  },\n";
  write_ranks(out, resources, data.ranks);
  write_layers(out, data.layers);
  write_artifacts(out, data.artifacts);
  out << "  \"results_root\": " << json_string(results_root_text) << "\n"
      << "}\n";
  out.close();
  if (!out) {
    throw std::runtime_error("Could not write run record: " + path.string());
  }
}

inline void save(const Board &board, std::string_view program,
                 const Resources &resources,
                 const std::vector<Field> &result,
                 const OutputOptions &options, const ReportData &data = {}) {
  const auto ended_at = format_jst(std::time(nullptr));
  const auto root = results_root();
  const auto directory = root / board.game /
      (std::to_string(board.pits) + "-" + std::to_string(board.stones));
  std::filesystem::create_directories(directory);
  const auto stem = format_jst(started_at_storage(), true);
  std::string temporary = (directory / ".record-XXXXXX").string();
  const int fd = mkstemp(temporary.data());
  if (fd == -1) {
    throw std::system_error(errno, std::generic_category(), "mkstemp");
  }
  close(fd);
  try {
    write_run_json(temporary, board, program, resources, options, result,
                   data, ended_at, root.string());
    // Atomically publish only complete records. Concurrent jobs may start
    // in the same second, so never replace an existing destination.
    for (std::uint64_t index = 0; ; ++index) {
      const auto suffix = index == 0 ? "" : "_" + std::to_string(index);
      const auto path = directory / (stem + suffix + ".json");
      std::error_code error;
      std::filesystem::create_hard_link(temporary, path, error);
      if (error == std::errc::file_exists) {
        continue;
      }
      if (error) {
        throw std::system_error(error, "Could not publish " + path.string());
      }
      std::clog << "Saved run record to " << path.string() << '\n';
      break;
    }
  } catch (...) {
    std::error_code ignored;
    std::filesystem::remove(temporary, ignored);
    throw;
  }
  std::filesystem::remove(temporary);
}

} // namespace search_report
