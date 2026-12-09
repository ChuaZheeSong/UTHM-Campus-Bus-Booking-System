@echo off
where cmake >nul 2>nul
if errorlevel 1 (
    echo CMake was not found. Building with g++ instead.
    where g++ >nul 2>nul
    if errorlevel 1 (
        echo Install CMake and a C++17 compiler, or add g++ to PATH.
        exit /b 1
    )
    g++ -std=c++17 -Wall -Wextra -Werror -pedantic main.cpp BusBooking.cpp ConsoleUI.cpp -o bus_booking_system.exe
    if errorlevel 1 exit /b 1
    g++ -std=c++17 -Wall -Wextra -Werror -pedantic tests.cpp BusBooking.cpp -o bus_booking_tests.exe
    if errorlevel 1 exit /b 1
    exit /b 0
)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 exit /b 1
cmake --build build --config Release
if errorlevel 1 exit /b 1
exit /b 0
