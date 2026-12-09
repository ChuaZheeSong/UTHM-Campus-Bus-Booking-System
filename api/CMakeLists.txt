cmake_minimum_required(VERSION 3.24)
project(uthm_bus_api LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
find_package(Threads REQUIRED)
find_package(SQLite3 REQUIRED)

set(HTTPLIB_USE_OPENSSL_IF_AVAILABLE ON CACHE BOOL "" FORCE)
FetchContent_Declare(
    cpp-httplib
    URL https://github.com/yhirose/cpp-httplib/archive/refs/tags/v0.18.3.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_Declare(
    nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(cpp-httplib nlohmann_json)

add_executable(uthm_bus_api main.cpp ../BusBooking.cpp ../DomainModels.cpp)
target_include_directories(uthm_bus_api PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(uthm_bus_api PRIVATE
    httplib::httplib
    nlohmann_json::nlohmann_json
    Threads::Threads
    SQLite3::SQLite3
)
if(MSVC)
    target_compile_options(uthm_bus_api PRIVATE /W4 /WX)
else()
    target_compile_options(uthm_bus_api PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
