#include <charconv>
#include <cstddef>
#include <exception>
#include <iostream>
#include <limits>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

using Board = std::vector<std::size_t>;

bool parse_count(std::string_view input, std::size_t &value) {
  const auto end = input.data() + input.size();
  const auto result = std::from_chars(input.data(), end, value);
  return result.ec == std::errc{} && result.ptr == end;
}

void sow(Board &board, std::size_t pit) {
  const auto stones = board[pit];
  board[pit] = 0;

  // Each full lap places one stone in every cell and ends at the source pit.
  const auto full_laps = stones / board.size();
  if (full_laps != 0) {
    for (auto &cell : board) {
      cell += full_laps;
    }
  }

  auto landing = pit;
  const auto remaining = stones % board.size();
  for (std::size_t i = 0; i < remaining; ++i) {
    landing = (landing + 1) % board.size();
    ++board[landing];
  }
}

void print_board(const Board &board) {
  for (std::size_t i = 0; i < board.size(); ++i) {
    if (i != 0) {
      std::cout << ' ';
    }
    std::cout << board[i];
  }
  std::cout << '\n';
}

void print_successors(const Board &board, std::size_t m) {
  for (std::size_t pit = 0; pit < m; ++pit) {
    if (board[pit] == 0) {
      continue;
    }
    auto successor = board;
    sow(successor, pit);
    print_board(successor);
  }
}

} // namespace

int main(int argc, char *argv[]) {
  if (argc != 3) {
    std::cerr << "Usage: " << argv[0] << " m n\n";
    return 1;
  }

  std::size_t m = 0;
  std::size_t n = 0;
  if (!parse_count(argv[1], m) || !parse_count(argv[2], n) || m == 0 ||
      n == 0) {
    std::cerr << "m and n must be positive integers.\n";
    return 1;
  }
  const auto max_count = std::numeric_limits<std::size_t>::max();
  if (m > max_count / 2 - 1 || n > max_count / (2 * m)) {
    std::cerr << "Board size or total stone count is too large.\n";
    return 1;
  }

  try {
    Board board(2 * (m + 1), n);
    board[m] = 0;
    board.back() = 0;
    print_board(board);
    print_successors(board, m);
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
