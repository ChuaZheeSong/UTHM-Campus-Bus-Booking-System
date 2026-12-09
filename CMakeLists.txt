cmake_minimum_required(VERSION 3.16)
project(UTHM_Campus_Bus_Booking_System VERSION 2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

enable_testing()

find_package(SQLite3 REQUIRED)

add_library(bus_booking_domain DomainModels.cpp)
target_include_directories(bus_booking_domain PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

add_subdirectory(api)

add_library(bus_booking_core BusBooking.cpp)
target_include_directories(bus_booking_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(bus_booking_core PUBLIC bus_booking_domain SQLite3::SQLite3)

add_executable(bus_booking_system main.cpp ConsoleUI.cpp ApiClient.cpp)
target_link_libraries(bus_booking_system PRIVATE
    bus_booking_domain
    httplib::httplib
    nlohmann_json::nlohmann_json
)

add_executable(bus_booking_tests tests.cpp)
target_link_libraries(bus_booking_tests PRIVATE bus_booking_core)
add_test(NAME bus_booking_tests COMMAND bus_booking_tests)

if(MSVC)
    target_compile_options(bus_booking_core PRIVATE /W4 /WX)
    target_compile_options(bus_booking_domain PRIVATE /W4 /WX)
    target_compile_options(bus_booking_system PRIVATE /W4 /WX)
    target_compile_options(bus_booking_tests PRIVATE /W4 /WX)
    target_compile_options(uthm_bus_api PRIVATE /W4 /WX)
else()
    target_compile_options(bus_booking_core PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(bus_booking_domain PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(bus_booking_system PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(bus_booking_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_compile_options(uthm_bus_api PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
