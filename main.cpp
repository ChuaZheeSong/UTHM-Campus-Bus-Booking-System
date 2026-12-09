#include "BusBooking.h"
#include "ConsoleUI.h"

#include <exception>
#include <filesystem>
#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    std::filesystem::path dataDirectory = "data";
    if (argc == 3 && std::string(argv[1]) == "--data") {
        dataDirectory = argv[2];
    } else if (argc != 1) {
        std::cerr << "Usage: bus_booking_system [--data DIRECTORY]\n";
        return 2;
    }

    try {
        BusBookingSystem system(dataDirectory);
        ConsoleUI console(system);
        console.run();
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << "Application failed to initialize: " << exception.what() << '\n';
        return 1;
    }
}
