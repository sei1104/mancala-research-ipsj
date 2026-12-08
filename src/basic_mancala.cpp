#include <algorithm>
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

// Return m when none of the current player's pits contains a stone.
std::size_t first_legal_pit(const Board &board, std::size_t m) {
  const auto own_pits_end = board.begin() + m;
  const auto pit = std::find_if(board.begin(), own_pits_end,
                                [](std::size_t stones) { return stones != 0; });
  return static_cast<std::size_t>(pit - board.begin());
}

std::size_t sow(Board &board, std::size_t pit) {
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
  return landing;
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

void play(std::size_t m, std::size_t n, std::size_t k) {
  Board board(2 * (m + 1), n);
  board[m] = 0;
  board.back() = 0;
  print_board(board);

  for (std::size_t moves = 0; moves < k; ++moves) {
    const auto pit = first_legal_pit(board, m);
    if (pit == m) {
      break;
    }
    const auto landing = sow(board, pit);
    if (landing != m) {
      std::rotate(board.begin(), board.begin() + (m + 1), board.end());
    }
  }
  print_board(board);
}

} // namespace

int main(int argc, char *argv[]) {
  if (argc != 4) {
    std::cerr << "Usage: " << argv[0] << " m n k\n";
    return 1;
  }

  std::size_t m = 0;
  std::size_t n = 0;
  std::size_t k = 0;
  if (!parse_count(argv[1], m) || !parse_count(argv[2], n) ||
      !parse_count(argv[3], k) || m == 0 || n == 0) {
    std::cerr
        << "m and n must be positive integers and k must be non-negative.\n";
    return 1;
  }
  const auto max_count = std::numeric_limits<std::size_t>::max();
  if (m > max_count / 2 - 1 || n > max_count / (2 * m)) {
    std::cerr << "Board size or total stone count is too large.\n";
    return 1;
  }

  try {
    play(m, n, k);
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
