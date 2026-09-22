cmake_minimum_required(VERSION 3.24)
project(cache_aware_inference_router CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

option(CAR_BUILD_TESTS "Build unit tests" ON)
option(CAR_ENABLE_ASAN "Build with AddressSanitizer" OFF)

if(CAR_ENABLE_ASAN)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

find_package(Threads REQUIRED)
find_package(OpenSSL REQUIRED)

include(FetchContent)

# System Boost packages on this machine are either too old (Homebrew's
# 1.60, predates Boost.Beast) or incompatible with current libc++
# (Anaconda's 1.82 breaks on std::decay removal). Vendor a modern
# Boost via CMake instead so the build is reproducible regardless of
# what's installed system-wide.
set(BOOST_INCLUDE_LIBRARIES asio beast system json)
set(BOOST_ENABLE_CMAKE ON)
FetchContent_Declare(
  Boost
  URL https://github.com/boostorg/boost/releases/download/boost-1.85.0/boost-1.85.0-cmake.tar.xz
)
FetchContent_MakeAvailable(Boost)

FetchContent_Declare(
  nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
)
FetchContent_MakeAvailable(nlohmann_json)

FetchContent_Declare(
  cxxopts
  GIT_REPOSITORY https://github.com/jarro2783/cxxopts.git
  GIT_TAG v3.2.0
)
FetchContent_MakeAvailable(cxxopts)

add_library(car_core
  src/prefix_trie.cpp
  src/routing_policy.cpp
  src/replica_pool.cpp
  src/http_client.cpp
  src/upstream_client.cpp
  src/openai_proxy.cpp
  src/metrics.cpp
  src/config.cpp
  src/tokenizer.cpp
)
target_include_directories(car_core PUBLIC include)
target_link_libraries(car_core PUBLIC
  Boost::asio
  Boost::beast
  Boost::system
  Threads::Threads
  OpenSSL::SSL
  OpenSSL::Crypto
  nlohmann_json::nlohmann_json
)
target_compile_options(car_core PUBLIC -Wall -Wextra -Wpedantic)

add_executable(car_router src/main.cpp)
target_link_libraries(car_router PRIVATE car_core cxxopts::cxxopts)

if(CAR_BUILD_TESTS)
  enable_testing()
  add_subdirectory(test)
endif()

add_subdirectory(tools/verify)
