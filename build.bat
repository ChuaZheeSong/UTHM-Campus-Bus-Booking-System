@echo off
where cmake >nul 2>nul
if errorlevel 1 (
    echo CMake was not found. Install CMake or use g++ manually:
    echo g++ -std=c++11 -Wall -Wextra -pedantic main.cpp BusBooking.cpp -o bus_booking_system.exe
    exit /b 1
)
cmake -S . -B build
cmake --build build --config Release
