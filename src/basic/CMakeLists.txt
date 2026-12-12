cmake_minimum_required(VERSION 3.24)
project(basic_mancala_ygm LANGUAGES CXX)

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

add_executable(basic_mancala_ygm basic_mancala_ygm.cpp)
target_compile_features(basic_mancala_ygm PRIVATE cxx_std_20)
target_link_libraries(basic_mancala_ygm PRIVATE ygm::ygm MPI::MPI_CXX)
