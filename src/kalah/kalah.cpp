#include "kalah_rules.hpp"

#include <exception>
#include <iostream>
#include <string_view>

namespace {

constexpr std::string_view usage = "Usage: kalah M N\n";

void print_state(const kalah::State &state, std::size_t pits) {
  switch (state.turn) {
    case kalah::Turn::south:
      std::cout << "turn=south";
      break;
    case kalah::Turn::north:
      std::cout << "turn=north";
      break;
    case kalah::Turn::finished:
      std::cout << "turn=finished";
      switch (kalah::winner(state, pits)) {
        case kalah::Winner::south:
          std::cout << " winner=south";
          break;
        case kalah::Winner::north:
          std::cout << " winner=north";
          break;
        case kalah::Winner::draw:
          std::cout << " winner=draw";
          break;
      }
      break;
  }
  std::cout << " board=";
  const char *separator = "";
  for (kalah::StoneCount stones : state.cells) {
    std::cout << separator << stones;
    separator = " ";
  }
  std::cout << '\n';
}

} // namespace

int main(int argc, char *argv[]) {
  if (argc == 2 && std::string_view(argv[1]) == "--help") {
    std::cout << usage;
    return 0;
  }

  try {
    const kalah::Setup setup = kalah::parse_setup(argc, argv);
    const kalah::State initial = kalah::initial_state(setup);
    kalah::SuccessorGenerator successors(setup.pits);

    std::cout << "initial ";
    print_state(initial, setup.pits);
    successors.expand(initial, [&](std::size_t pit, const kalah::State &next) {
      std::cout << "pit=" << pit << ' ';
      print_state(next, setup.pits);
    });
  } catch (const std::invalid_argument &error) {
    std::cerr << error.what() << '\n' << usage;
    return 2;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
