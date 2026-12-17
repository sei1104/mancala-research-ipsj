cmake_minimum_required(VERSION 3.24)
project(mancala_research LANGUAGES CXX)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

add_executable(basic_mancala src/basic/basic_mancala.cpp)
target_compile_features(basic_mancala PRIVATE cxx_std_17)

add_executable(basic_mancala_bfs src/basic/basic_mancala_bfs.cpp)
target_compile_features(basic_mancala_bfs PRIVATE cxx_std_17)

add_executable(kalah src/kalah/kalah.cpp)
target_compile_features(kalah PRIVATE cxx_std_17)

add_executable(kalah_bfs src/kalah/kalah_bfs.cpp)
target_compile_features(kalah_bfs PRIVATE cxx_std_17)

find_package(MPI REQUIRED COMPONENTS CXX)
include(FetchContent)

# YGM 0.9 links the unqualified target when using a system Cereal package.
find_package(cereal CONFIG QUIET)
if(TARGET cereal::cereal AND NOT TARGET cereal)
    add_library(cereal ALIAS cereal::cereal)
endif()

FetchContent_Declare(ygm
    GIT_REPOSITORY https://github.com/LLNL/ygm.git
    GIT_TAG v0.9
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(ygm)

add_executable(basic_mancala_ygm src/basic/basic_mancala_ygm.cpp)
target_compile_features(basic_mancala_ygm PRIVATE cxx_std_20)
target_link_libraries(basic_mancala_ygm PRIVATE ygm::ygm MPI::MPI_CXX)

add_executable(kalah_ygm src/kalah/kalah_ygm.cpp)
target_compile_features(kalah_ygm PRIVATE cxx_std_20)
target_link_libraries(kalah_ygm PRIVATE ygm::ygm MPI::MPI_CXX)

foreach(target IN ITEMS basic_mancala_bfs basic_mancala_ygm kalah_bfs kalah_ygm)
    target_compile_definitions(${target} PRIVATE
        MANCALA_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
endforeach()
