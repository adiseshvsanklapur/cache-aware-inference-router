FetchContent_Declare(
  catch2
  GIT_REPOSITORY https://github.com/catchorg/Catch2.git
  GIT_TAG v3.5.4
)
FetchContent_MakeAvailable(catch2)
list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")

add_executable(car_tests
  test_prefix_trie.cpp
  test_routing_policy.cpp
  test_replica_pool.cpp
  test_tokenizer.cpp
)
target_link_libraries(car_tests PRIVATE car_core Catch2::Catch2WithMain)

include(CTest)
include(Catch)
catch_discover_tests(car_tests)
