add_executable(car_verify verify_main.cpp)
target_link_libraries(car_verify PRIVATE car_core cxxopts::cxxopts)
