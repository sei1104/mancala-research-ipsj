#pragma once

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <sys/file.h>
#include <sys/resource.h>
#include <sys/utsname.h>

namespace search_report {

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
  std::vector<std::string> hostnames;
};

struct OutputOptions {
  bool dump_states = false;
  bool metrics = false;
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

inline Resources sequential_resources() {
  const auto peak = peak_rss_bytes();
  utsname host{};
  if (uname(&host) != 0) {
    throw std::system_error(errno, std::generic_category(), "uname");
  }
  return {1, 1, peak, peak, {host.nodename}};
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

inline void save(const Board &board, std::string_view program,
                 const Resources &resources, std::string_view counters,
                 const OutputOptions &options) {
#ifdef MANCALA_SOURCE_DIR
  const auto results_root =
      std::filesystem::path(MANCALA_SOURCE_DIR) / "docs/results";
#else
  const std::filesystem::path results_root = "docs/results";
#endif
  const auto directory = results_root / (std::to_string(resources.nodes) + "node") /
                         (std::to_string(resources.ranks) + "rank");
  std::string name = "m" + std::to_string(board.pits) + "_n" +
                     std::to_string(board.stones) + "_" + std::string(board.game);
  if (!board.rule_suffix.empty()) {
    name += '_';
    name += board.rule_suffix;
  }
  const auto path = directory / (name + ".md");
  std::filesystem::create_directories(directory);

  const auto now = std::time(nullptr);
  std::tm utc{};
  if (gmtime_r(&now, &utc) == nullptr) {
    throw std::runtime_error("Could not determine result timestamp");
  }
  constexpr double bytes_per_gb = 1'000'000'000.0;
  std::ostringstream entry;
  entry << "## " << std::put_time(&utc, "%Y-%m-%dT%H:%M:%SZ") << " — "
        << program << "\n\n"
        << "```ini\n"
        << "program=" << program << '\n'
        << "m=" << board.pits << '\n'
        << "n=" << board.stones << '\n'
        << "rule=" << board.rule << '\n'
        << "rank_count=" << resources.ranks << '\n'
        << "node_count=" << resources.nodes << '\n'
        << "hostname=";
  for (std::size_t i = 0; i < resources.hostnames.size(); ++i) {
    if (i != 0) {
      entry << ',';
    }
    entry << report_hostname(resources.hostnames[i]);
  }
  entry << '\n' << std::boolalpha
        << "dump_states=" << options.dump_states << '\n'
        << "metrics=" << options.metrics << '\n'
        << counters
        << std::fixed << std::setprecision(9)
        << "max_rank_peak_rss_gb=" << resources.max_peak_rss_bytes / bytes_per_gb
        << '\n'
        << "sum_rank_peak_rss_gb=" << resources.sum_peak_rss_bytes / bytes_per_gb
        << "\n```\n\n";

  const std::string record = entry.str();
  const auto close_file = [](std::FILE *file) { std::fclose(file); };
  const std::unique_ptr<std::FILE, decltype(close_file)> file(
      std::fopen(path.c_str(), "a"), close_file);
  // Keep each Markdown section together when several jobs finish at once.
  if (!file || flock(fileno(file.get()), LOCK_EX) != 0 ||
      std::fwrite(record.data(), 1, record.size(), file.get()) != record.size() ||
      std::fflush(file.get()) != 0) {
    throw std::system_error(errno, std::generic_category(),
                            "Could not append search result to " + path.string());
  }
  std::clog << "Saved search result to " << path.string() << '\n';
}

} // namespace search_report
