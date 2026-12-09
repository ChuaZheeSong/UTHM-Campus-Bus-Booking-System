@echo off
where cmake >nul 2>nul
if errorlevel 1 (
    echo CMake 3.24 or newer is required to build the API and terminal client.
    exit /b 1
)

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 exit /b 1
cmake --build build --config Release
if errorlevel 1 exit /b 1
ctest --test-dir build -C Release --output-on-failure
if errorlevel 1 exit /b 1
