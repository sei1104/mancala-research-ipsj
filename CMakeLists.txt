cmake_minimum_required(VERSION 3.24)
project(mancala_research LANGUAGES CXX)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Capture build provenance for structured result records.
find_package(Git QUIET)
set(MANCALA_GIT_COMMIT "unknown")
set(MANCALA_GIT_DIRTY "false")
if(GIT_FOUND)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        RESULT_VARIABLE GIT_HEAD_RESULT
        OUTPUT_VARIABLE GIT_HEAD_OUTPUT
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    if(GIT_HEAD_RESULT EQUAL 0 AND NOT GIT_HEAD_OUTPUT STREQUAL "")
        set(MANCALA_GIT_COMMIT "${GIT_HEAD_OUTPUT}")
    endif()
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" status --porcelain
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        RESULT_VARIABLE GIT_STATUS_RESULT
        OUTPUT_VARIABLE GIT_STATUS_OUTPUT
        ERROR_QUIET
    )
    if(GIT_STATUS_RESULT EQUAL 0 AND NOT GIT_STATUS_OUTPUT STREQUAL "")
        set(MANCALA_GIT_DIRTY "true")
    endif()
endif()
add_compile_definitions(
    MANCALA_GIT_COMMIT="${MANCALA_GIT_COMMIT}"
    MANCALA_GIT_DIRTY="${MANCALA_GIT_DIRTY}"
    MANCALA_BUILD_TYPE="${CMAKE_BUILD_TYPE}"
    MANCALA_CXX_COMPILER_ID="${CMAKE_CXX_COMPILER_ID}"
    MANCALA_CXX_COMPILER_VERSION="${CMAKE_CXX_COMPILER_VERSION}"
)

add_executable(mancala_basic src/basic/mancala_basic.cpp)
target_compile_features(mancala_basic PRIVATE cxx_std_17)

add_executable(mancala_basic_bfs src/basic/mancala_basic_bfs.cpp)
target_compile_features(mancala_basic_bfs PRIVATE cxx_std_17)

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

add_executable(mancala_basic_ygm src/basic/mancala_basic_ygm.cpp)
target_compile_features(mancala_basic_ygm PRIVATE cxx_std_20)
target_link_libraries(mancala_basic_ygm PRIVATE ygm::ygm MPI::MPI_CXX)

add_executable(kalah_ygm src/kalah/kalah_ygm.cpp)
target_compile_features(kalah_ygm PRIVATE cxx_std_20)
target_link_libraries(kalah_ygm PRIVATE ygm::ygm MPI::MPI_CXX)

foreach(target IN ITEMS mancala_basic_bfs mancala_basic_ygm kalah_bfs kalah_ygm)
    target_compile_definitions(${target} PRIVATE
        MANCALA_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
endforeach()
foreach(target IN ITEMS mancala_basic_ygm kalah_ygm)
    target_compile_definitions(${target} PRIVATE MANCALA_HAS_MPI=1)
endforeach()
