#include "ApiClient.h"
#include "ConsoleUI.h"

#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    const char* configuredUrl = std::getenv("UTHM_API_BASE_URL");
    std::string apiUrl = configuredUrl != nullptr && *configuredUrl != '\0'
        ? configuredUrl : "http://127.0.0.1:8080";
    if (argc == 3 && std::string(argv[1]) == "--api") {
        apiUrl = argv[2];
    } else if (argc != 1) {
        std::cerr << "Usage: bus_booking_system [--api API_BASE_URL]\n";
        return 2;
    }

    try {
        ApiClient system(apiUrl);
        std::cout << "Connecting to UTHM Pagoh API at " << apiUrl << "...\n";
        (void)system.simulatedDateTime();
        ConsoleUI console(system);
        console.run();
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << "Application failed to initialize: " << exception.what() << '\n';
        return 1;
    }
}
