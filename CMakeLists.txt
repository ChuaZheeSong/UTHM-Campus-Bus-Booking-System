cmake_minimum_required(VERSION 3.16)
project(UTHM_Campus_Bus_Booking_System LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(bus_booking_system main.cpp BusBooking.cpp)
