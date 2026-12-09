#include "ConsoleUI.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {

std::string trimText(const std::string& value) {
    const auto first = std::find_if_not(value.begin(), value.end(),
        [](unsigned char ch) { return std::isspace(ch) != 0; });
    const auto last = std::find_if_not(value.rbegin(), value.rend(),
        [](unsigned char ch) { return std::isspace(ch) != 0; }).base();
    return first < last ? std::string(first, last) : std::string();
}

std::string uppercase(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::toupper(ch));
    });
    return value;
}

bool isActive(BookingStatus status) {
    return status == BookingStatus::Confirmed;
}

} // namespace

ConsoleUI::ConsoleUI(ApiClient& system) : system_(system), running_(true) {}

std::optional<std::string> ConsoleUI::prompt(const std::string& label) {
    std::cout << label;
    std::cout.flush();
    std::string value;
    if (!std::getline(std::cin, value)) {
        running_ = false;
        return std::nullopt;
    }
    value = trimText(value);
    if (uppercase(value) == "B") return std::nullopt;
    return value;
}

std::optional<int> ConsoleUI::number(const std::string& label, int minimum, int maximum) {
    while (running_) {
        const auto text = prompt(label);
        if (!text) return std::nullopt;
        int value = 0;
        const char* first = text->data();
        const char* last = first + text->size();
        const auto parsed = std::from_chars(first, last, value);
        if (text->empty() || parsed.ec != std::errc() || parsed.ptr != last ||
            value < minimum || value > maximum) {
            std::cout << "Enter a whole number from " << minimum << " to " << maximum
                      << " (or B to go back).\n";
            continue;
        }
        return value;
    }
    return std::nullopt;
}

std::optional<std::string> ConsoleUI::promptDate() {
    const std::string current = SimulatedClock::date(system_.simulatedNow());
    while (running_) {
        const auto value = prompt("Travel date YYYY-MM-DD [Enter for " + current + "]: ");
        if (!value) return std::nullopt;
        if (value->empty()) return current;
        try {
            (void)SimulatedClock::parse(*value, "00:00");
            return *value;
        } catch (const std::exception& exception) {
            std::cout << exception.what() << '\n';
        }
    }
    return std::nullopt;
}

void ConsoleUI::printBanner() const {
    std::cout << "\n============================================================\n"
              << "         UTHM PAGOH CAMPUS BUS BOOKING SYSTEM\n"
              << "============================================================\n"
              << " SIMULATED DATE : " << SimulatedClock::date(system_.simulatedNow()) << '\n'
              << " SIMULATED TIME : " << SimulatedClock::time(system_.simulatedNow()) << " MYT\n"
              << " ROUTE          : Kolej Kediaman Pagoh <-> Masjid Haji Muhammad Yassin\n"
              << " TIMETABLE      : Configured Pagoh schedule | 40 seats per trip\n"
              << "============================================================\n";
}

void ConsoleUI::run() {
    while (running_) {
        printBanner();
        std::cout << "1. Student Mode\n"
                  << "2. Admin / Driver Mode\n"
                  << "0. Exit\n\n";
        const auto choice = number("Select option: ", 0, 2);
        if (!choice) continue;
        if (*choice == 0) {
            std::cout << "Goodbye. All successful changes have been saved.\n";
            return;
        }
        if (*choice == 1) studentMenu();
        else adminLogin();
    }
}

void ConsoleUI::studentMenu() {
    while (running_) {
        std::cout << "\n------------------- STUDENT MODE -------------------\n"
                  << "1. Register / Select Student\n"
                  << "2. View Bus Routes and Stops\n"
                  << "3. Search Available Trips\n"
                  << "4. View Bus Schedule\n"
                  << "5. Book a Bus Seat\n"
                  << "6. View My Bookings\n"
                  << "7. Cancel Booking\n"
                  << "8. View Account Status\n"
                  << "0. Back to Main Menu\n";
        const auto choice = number("Select option: ", 0, 8);
        if (!choice) continue;
        if (*choice == 0) return;
        switch (*choice) {
        case 1: registerOrSelectStudent(); break;
        case 2: showRoutes(); break;
        case 3: showSchedule(true); break;
        case 4: showSchedule(); break;
        case 5: searchAndBook(); break;
        case 6: showMyBookings(); break;
        case 7: cancelBooking(); break;
        case 8: showAccountStatus(); break;
        default: break;
        }
    }
}

void ConsoleUI::adminLogin() {
    for (int attempt = 1; attempt <= 3 && running_; ++attempt) {
        const auto pin = prompt("Admin PIN (B to return): ");
        if (!pin) return;
        try {
            if (system_.adminLogin(*pin)) {
                adminMenu();
                return;
            }
        } catch (const std::exception& exception) {
            const std::string message = exception.what();
            if (message.find("Incorrect admin PIN") == std::string::npos) {
                std::cout << "Admin sign-in failed: " << message << '\n';
                return;
            }
        }
        std::cout << "Incorrect PIN. Attempt " << attempt << " of 3.\n";
    }
    if (running_) std::cout << "Access denied. Returning to the main menu.\n";
}

void ConsoleUI::adminMenu() {
    while (running_) {
        std::cout << "\n---------------- ADMIN / DRIVER ----------------\n"
                  << "1. View All Bus Trips\n"
                  << "2. View Trip Seat Availability\n"
                  << "3. Process Bus Attendance\n"
                  << "4. View Student No-Show Records\n"
                  << "5. View Locked Accounts\n"
                  << "6. View Booking Records\n"
                  << "7. Demo Clock Controls\n"
                  << "8. Reset Demo Data\n"
                  << "0. Back to Main Menu\n";
        const auto choice = number("Select option: ", 0, 8);
        if (!choice) continue;
        if (*choice == 0) return;
        switch (*choice) {
        case 1: showSchedule(); break;
        case 2: viewSeatAvailability(); break;
        case 3: processAttendance(); break;
        case 4: showStudentRecords(); break;
        case 5: showLockedAccounts(); break;
        case 6: showAllBookings(); break;
        case 7: clockMenu(); break;
        case 8: resetDemoData(); break;
        default: break;
        }
    }
}

void ConsoleUI::registerOrSelectStudent() {
    const auto idText = prompt("Student ID (two letters + six digits): ");
    if (!idText || !running_) return;
    const std::string id = BusBookingSystem::normalizeStudentId(*idText);
    if (!BusBookingSystem::validStudentId(id)) {
        std::cout << "Invalid Student ID. Example: AI230001.\n";
        return;
    }
    try {
        const Student existing = system_.studentStatus(id);
        currentStudentId_ = existing.id();
        std::cout << "Selected " << existing.name() << " (" << existing.id() << ").\n";
        if (existing.isLocked(system_.simulatedNow())) {
            std::cout << "ACCOUNT LOCKED until " << SimulatedClock::dateTime(existing.lockUntil())
                      << ".\n";
        }
    } catch (const std::invalid_argument&) {
        const auto name = prompt("Full name: ");
        if (!name || !running_) return;
        try {
            const Student student = system_.registerStudent(id, *name);
            currentStudentId_ = student.id();
            std::cout << "Student registered and selected: " << student.name() << ".\n";
        } catch (const std::exception& exception) {
            std::cout << "Registration failed: " << exception.what() << '\n';
        }
    } catch (const std::exception& exception) {
        std::cout << "Unable to load account: " << exception.what() << '\n';
    }
}

void ConsoleUI::showRoutes() const {
    std::cout << "\nUTHM PAGOH ROUTE\n"
              << std::left << std::setw(10) << "Route ID" << std::setw(48) << "Residential College"
              << std::setw(12) << "Minutes" << "Direction\n";
    for (const Route& route : system_.routes()) {
        std::cout << std::left << std::setw(10) << route.id
                  << std::setw(48) << route.college
                  << std::setw(12) << route.durationMinutes
                  << route.college << " <-> "
                  << (route.campusStops.empty() ? "No campus stop configured"
                                                : route.campusStops.front()) << '\n';
    }
    std::cout << "\nCampus stops:\n";
    const auto stops = system_.campusStops();
    for (std::size_t index = 0; index < stops.size(); ++index) {
        std::cout << std::setw(2) << index + 1 << ". " << stops[index] << '\n';
    }
}

std::string ConsoleUI::directionLabel(TripDirection direction) {
    return direction == TripDirection::ToCampus
        ? "Kolej Kediaman Pagoh -> Masjid Haji Muhammad Yassin"
        : "Masjid Haji Muhammad Yassin -> Kolej Kediaman Pagoh";
}

void ConsoleUI::printTrips(const std::vector<BusTrip>& trips) const {
    if (trips.empty()) {
        std::cout << "No trips match this date and route.\n";
        return;
    }
    std::cout << std::left << std::setw(38) << "Trip ID" << std::setw(19) << "Bus"
              << std::setw(8) << "Depart" << std::setw(8) << "Arrive"
              << std::setw(10) << "Duration" << std::setw(13) << "Seats"
              << "Status\n";
    const std::time_t now = system_.simulatedNow();
    for (const BusTrip& trip : trips) {
        std::cout << std::left << std::setw(38) << trip.id
                  << std::setw(19) << trip.busId
                  << std::setw(8) << SimulatedClock::time(trip.departure)
                  << std::setw(8) << SimulatedClock::time(trip.arrival)
                  << std::setw(10) << (trip.arrival - trip.departure) / 60
                  << std::setw(13) << (std::to_string(trip.availableSeats()) + "/40")
                  << (trip.departure <= now ? "DEPARTED" :
                      (trip.availableSeats() == 0 ? "FULL" : "SCHEDULED"))
                  << '\n';
    }
}

void ConsoleUI::showSchedule(bool availableOnly) {
    const auto date = promptDate();
    if (!date || !running_) return;
    const auto routes = system_.routes();
    for (std::size_t index = 0; index < routes.size(); ++index) {
        std::cout << index + 1 << ". " << routes[index].id << " - " << routes[index].college << '\n';
    }
    const auto routeChoice = number("Select route number (0 to go back): ", 0,
                                    static_cast<int>(routes.size()));
    if (!routeChoice || *routeChoice == 0) return;
    const Route& route = routes[static_cast<std::size_t>(*routeChoice - 1)];
    std::cout << "1. Kolej Kediaman Pagoh -> Masjid Haji Muhammad Yassin\n"
              << "2. Masjid Haji Muhammad Yassin -> Kolej Kediaman Pagoh\n";
    const auto directionChoice = number("Direction: ", 0, 2);
    if (!directionChoice || *directionChoice == 0) return;
    const TripDirection direction = *directionChoice == 1
        ? TripDirection::ToCampus : TripDirection::ToCollege;
    std::vector<BusTrip> selected;
    const std::time_t now = system_.simulatedNow();
    for (const BusTrip& trip : system_.tripsForDate(*date)) {
        if (trip.routeId != route.id || trip.direction != direction) continue;
        if (availableOnly &&
            (trip.departure <= now || trip.availableSeats() == 0)) continue;
        selected.push_back(trip);
    }
    std::cout << "\n" << *date << " | " << route.college << " | "
              << directionLabel(direction) << " | Pagoh timetable";
    if (availableOnly) std::cout << " | future trips with available seats";
    std::cout << '\n';
    printTrips(selected);
}

std::optional<std::string> ConsoleUI::chooseTrip(const std::string& date,
                                                  const Route& route,
                                                  TripDirection direction) {
    std::vector<BusTrip> selected;
    const std::time_t now = system_.simulatedNow();
    for (const BusTrip& trip : system_.tripsForDate(date)) {
        if (trip.routeId == route.id && trip.direction == direction &&
            trip.departure > now) selected.push_back(trip);
    }
    printTrips(selected);
    if (selected.empty()) return std::nullopt;
    const auto value = prompt("Trip ID (B to go back): ");
    if (!value || !running_) return std::nullopt;
    const auto found = std::find_if(selected.begin(), selected.end(),
        [&](const BusTrip& trip) { return trip.id == *value; });
    if (found == selected.end()) {
        std::cout << "That Trip ID is not in the displayed route/date.\n";
        return std::nullopt;
    }
    return found->id;
}

std::optional<std::string> ConsoleUI::chooseCampusStop() const {
    const auto stops = system_.campusStops();
    for (std::size_t index = 0; index < stops.size(); ++index) {
        std::cout << index + 1 << ". " << stops[index] << '\n';
    }
    std::cout << "0. Back\n";
    std::string line;
    while (true) {
        std::cout << "Select campus stop number: ";
        std::cout.flush();
        if (!std::getline(std::cin, line)) return std::nullopt;
        line = trimText(line);
        if (uppercase(line) == "B" || line == "0") return std::nullopt;
        int choice = 0;
        const auto parsed = std::from_chars(line.data(), line.data() + line.size(), choice);
        if (parsed.ec == std::errc() && parsed.ptr == line.data() + line.size() &&
            choice >= 1 && choice <= static_cast<int>(stops.size())) {
            return stops[static_cast<std::size_t>(choice - 1)];
        }
        std::cout << "Choose a listed stop number, or 0 to go back.\n";
    }
}

void ConsoleUI::printSeatMap(const BusTrip& trip) const {
    std::cout << "\n================ BUS SEAT MAP ================\n";
    for (int seat = 1; seat <= trip.capacity; ++seat) {
        if (trip.occupiedSeats.count(seat) == 0) {
            std::cout << '[' << std::setfill('0') << std::setw(2) << seat << std::setfill(' ') << "] ";
        } else {
            std::cout << "[XX] ";
        }
        if (seat % 5 == 0) std::cout << '\n';
    }
    std::cout << "Legend: [NN] Available | [XX] Occupied\n"
              << "Available seats: " << trip.availableSeats() << '/' << trip.capacity << "\n";
}

void ConsoleUI::searchAndBook() {
    std::string studentId = currentStudentId_;
    std::string studentName;
    if (studentId.empty()) {
        const auto id = prompt("Student ID (or B to cancel): ");
        if (!id || !running_) return;
        studentId = BusBookingSystem::normalizeStudentId(*id);
        try {
            studentName = system_.studentStatus(studentId).name();
        } catch (const std::invalid_argument&) {
            const auto name = prompt("Student not found. Enter full name to register: ");
            if (!name || !running_) return;
            try {
                studentName = system_.registerStudent(studentId, *name).name();
            } catch (const std::exception& exception) {
                std::cout << "Unable to register: " << exception.what() << '\n';
                return;
            }
        }
    }
    try {
        const Student student = system_.studentStatus(studentId);
        studentName = student.name();
        if (student.isLocked(system_.simulatedNow())) {
            std::cout << "Booking blocked. Account is locked until "
                      << SimulatedClock::dateTime(student.lockUntil()) << ".\n";
            return;
        }
    } catch (const std::exception& exception) {
        std::cout << exception.what() << '\n';
        return;
    }

    const auto date = promptDate();
    if (!date || !running_) return;
    const auto routes = system_.routes();
    for (std::size_t index = 0; index < routes.size(); ++index) {
        std::cout << index + 1 << ". " << routes[index].id << " - " << routes[index].college << '\n';
    }
    const auto routeChoice = number("Select route number (0 to go back): ", 0,
                                    static_cast<int>(routes.size()));
    if (!routeChoice || *routeChoice == 0) return;
    const Route& route = routes[static_cast<std::size_t>(*routeChoice - 1)];
    std::cout << "1. Kolej Kediaman Pagoh -> Masjid Haji Muhammad Yassin\n"
              << "2. Masjid Haji Muhammad Yassin -> Kolej Kediaman Pagoh\n";
    const auto directionChoice = number("Direction: ", 0, 2);
    if (!directionChoice || *directionChoice == 0) return;
    const TripDirection direction = *directionChoice == 1
        ? TripDirection::ToCampus : TripDirection::ToCollege;
    auto tripId = chooseTrip(*date, route, direction);
    if (!tripId || !running_) return;

    BusTrip selected = system_.trip(*tripId);
    auto seats = system_.availableSeats(*tripId);
    if (seats.empty()) {
        try {
            const BusTrip next = system_.nextAvailableTrip(*tripId);
            std::cout << "That bus is full. Next available trip: " << next.id << " at "
                      << SimulatedClock::time(next.departure) << " with "
                      << next.availableSeats() << " seat(s).\n";
            const auto accept = prompt("Use this next trip? (Y/N): ");
            if (!accept || uppercase(*accept) != "Y") return;
            selected = next;
            tripId = next.id;
            seats = system_.availableSeats(*tripId);
        } catch (const std::exception& exception) {
            std::cout << exception.what() << '\n';
            return;
        }
    }

    std::string pickup;
    std::string destination;
    if (direction == TripDirection::ToCampus) {
        pickup = route.college;
        const auto stop = chooseCampusStop();
        if (!stop) return;
        destination = *stop;
    } else {
        const auto stop = chooseCampusStop();
        if (!stop) return;
        pickup = *stop;
        destination = route.college;
    }

    printSeatMap(selected);
    const auto seat = number("Choose an available seat (1-40, 0 to cancel): ", 0, 40);
    if (!seat || *seat == 0) return;
    try {
        const Booking booking = system_.bookSeat(studentId, studentName, selected.id,
                                                  pickup, destination, *seat);
        printReceipt(booking);
    } catch (const std::exception& exception) {
        std::cout << "Booking failed: " << exception.what() << '\n';
        try {
            const BusTrip refreshed = system_.trip(selected.id);
            if (refreshed.availableSeats() == 0) {
                const BusTrip next = system_.nextAvailableTrip(selected.id);
                std::cout << "Next available departure is " << next.id << " at "
                          << SimulatedClock::time(next.departure) << ".\n";
            }
        } catch (const std::exception& suggestionError) {
            std::cout << "No next-departure suggestion: " << suggestionError.what() << '\n';
        }
    }
}

void ConsoleUI::printReceipt(const Booking& booking) const {
    const BusTrip trip = system_.trip(booking.tripId);
    const Student student = system_.studentStatus(booking.studentId);
    std::cout << "\n============================================================\n"
              << "          UTHM PAGOH CAMPUS BUS BOOKING\n"
              << "                     E-TICKET\n"
              << "============================================================\n"
              << "Booking ID      : " << booking.id << '\n'
              << "Student ID      : " << booking.studentId << " (" << student.name() << ")\n"
              << "Trip ID         : " << trip.id << '\n'
              << "Bus             : " << trip.busId << '\n'
              << "From            : " << booking.pickup << '\n'
              << "To              : " << booking.destination << '\n'
              << "Seat Number     : " << booking.seatNumber << '\n'
              << "Departure       : " << SimulatedClock::date(trip.departure) << " "
              << SimulatedClock::time(trip.departure) << '\n'
              << "Arrival         : " << SimulatedClock::time(trip.arrival) << '\n'
              << "Duration        : " << (trip.arrival - trip.departure) / 60 << " minutes\n"
              << "Cancel cutoff   : At least 60 minutes before departure\n"
              << "Status          : CONFIRMED\n"
              << "============================================================\n"
              << "             THANK YOU FOR TRAVELLING\n";
}

void ConsoleUI::showMyBookings() {
    const auto idText = prompt("Student ID [Enter for " +
        (currentStudentId_.empty() ? std::string("none selected") : currentStudentId_) + "]: ");
    if (!idText || !running_) return;
    const std::string id = BusBookingSystem::normalizeStudentId(
        idText->empty() ? currentStudentId_ : *idText);
    if (id.empty()) {
        std::cout << "Select a student first.\n";
        return;
    }
    try {
        const auto records = system_.bookingsForStudent(id);
        if (records.empty()) {
            std::cout << "No bookings found for " << id << ".\n";
            return;
        }
        for (const Booking& booking : records) {
            const BusTrip trip = system_.trip(booking.tripId);
            std::cout << booking.id << " | " << booking.tripId << " | "
                      << booking.pickup << " -> " << booking.destination << " | seat "
                      << booking.seatNumber << " | " << SimulatedClock::dateTime(trip.departure)
                      << " | " << BusBookingSystem::statusName(booking.status) << '\n';
        }
    } catch (const std::exception& exception) {
        std::cout << "Unable to show bookings: " << exception.what() << '\n';
    }
}

void ConsoleUI::cancelBooking() {
    const auto idText = prompt("Student ID [Enter for " +
        (currentStudentId_.empty() ? std::string("none selected") : currentStudentId_) + "]: ");
    if (!idText || !running_) return;
    const std::string id = BusBookingSystem::normalizeStudentId(
        idText->empty() ? currentStudentId_ : *idText);
    if (id.empty()) {
        std::cout << "Select a student first.\n";
        return;
    }
    const auto records = system_.bookingsForStudent(id);
    std::vector<Booking> active;
    for (const Booking& booking : records) {
        if (isActive(booking.status)) active.push_back(booking);
    }
    if (active.empty()) {
        std::cout << "No confirmed bookings are available to cancel.\n";
        return;
    }
    for (const Booking& booking : active) {
        const BusTrip trip = system_.trip(booking.tripId);
        std::cout << booking.id << " | " << booking.tripId << " | seat " << booking.seatNumber
                  << " | departs " << SimulatedClock::dateTime(trip.departure) << '\n';
    }
    const auto bookingId = prompt("Booking ID to cancel: ");
    if (!bookingId || !running_) return;
    try {
        const auto found = std::find_if(active.begin(), active.end(),
            [&](const Booking& booking) { return booking.id == *bookingId; });
        if (found == active.end()) throw std::invalid_argument("Booking ID is not in this student's list.");
        const BusTrip before = system_.trip(found->tripId);
        const std::time_t remaining = before.departure - system_.simulatedNow();
        const Booking cancelled = system_.cancelBooking(id, *bookingId);
        std::cout << "CANCELLED. Seat " << cancelled.seatNumber
                  << " is immediately available. Time remaining at cancellation: "
                  << SimulatedClock::duration(remaining) << ".\n";
    } catch (const std::exception& exception) {
        std::cout << exception.what() << '\n';
    }
}

void ConsoleUI::showAccountStatus() {
    const auto idText = prompt("Student ID [Enter for " +
        (currentStudentId_.empty() ? std::string("none selected") : currentStudentId_) + "]: ");
    if (!idText || !running_) return;
    const std::string id = BusBookingSystem::normalizeStudentId(
        idText->empty() ? currentStudentId_ : *idText);
    try {
        const Student student = system_.studentStatus(id);
        std::cout << student.id() << " | " << student.name() << " | no-show strikes: "
                  << student.noShowStrikes() << "/3 | ";
        if (student.isLocked(system_.simulatedNow())) {
            std::cout << "LOCKED until " << SimulatedClock::dateTime(student.lockUntil()) << '\n';
        } else {
            std::cout << "ACTIVE\n";
        }
    } catch (const std::exception& exception) {
        std::cout << exception.what() << '\n';
    }
}

void ConsoleUI::viewSeatAvailability() {
    const auto tripId = prompt("Trip ID: ");
    if (!tripId || !running_) return;
    try {
        const BusTrip selected = system_.trip(*tripId);
        printSeatMap(selected);
        std::cout << selected.id << " | " << selected.origin << " -> " << selected.destination
                  << " | departs " << SimulatedClock::dateTime(selected.departure) << '\n';
    } catch (const std::exception& exception) {
        std::cout << exception.what() << '\n';
    }
}

std::vector<std::string> ConsoleUI::splitIds(const std::string& value) {
    std::vector<std::string> ids;
    std::istringstream input(value);
    std::string id;
    while (std::getline(input, id, ',')) {
        id = trimText(id);
        if (!id.empty()) ids.push_back(id);
    }
    return ids;
}

void ConsoleUI::processAttendance() {
    const auto tripId = prompt("Trip ID to process: ");
    if (!tripId || !running_) return;
    try {
        const BusTrip selected = system_.trip(*tripId);
        if (selected.departure > system_.simulatedNow()) {
            std::cout << "Attendance is available only after departure.\n";
            return;
        }
        std::cout << "Confirmed passengers:\n";
        for (const Booking& booking : system_.bookingsForTrip(*tripId)) {
            if (booking.status == BookingStatus::Confirmed) {
                std::cout << "  " << booking.studentId << " | seat " << booking.seatNumber
                          << " | " << booking.pickup << " -> " << booking.destination << '\n';
            }
        }
        std::cout << "Enter boarded IDs one per line or comma-separated. Type DONE to finish.\n";
        std::vector<std::string> boarded;
        while (running_) {
            std::cout << "Boarded IDs: ";
            std::cout.flush();
            std::string line;
            if (!std::getline(std::cin, line)) {
                running_ = false;
                return;
            }
            if (uppercase(trimText(line)) == "DONE") break;
            const auto parsed = splitIds(line);
            boarded.insert(boarded.end(), parsed.begin(), parsed.end());
        }
        const auto outcomes = system_.processAttendance(*tripId, boarded);
        for (const AttendanceResult& item : outcomes) {
            std::cout << item.studentId << " -> "
                      << (item.status == BookingStatus::Boarded ? "BOARDED" : "NO_SHOW");
            if (item.status == BookingStatus::NoShow) {
                std::cout << " | strikes " << item.strikes << "/3";
                if (item.lockUntil != 0) {
                    std::cout << " | LOCKED until " << SimulatedClock::dateTime(item.lockUntil);
                }
            }
            std::cout << '\n';
        }
        std::cout << "Attendance saved. This trip cannot be processed again.\n";
    } catch (const std::exception& exception) {
        std::cout << "Attendance failed: " << exception.what() << '\n';
    }
}

void ConsoleUI::showStudentRecords() {
    for (const Student& student : system_.students()) {
        std::cout << student.id() << " | " << student.name() << " | strikes "
                  << student.noShowStrikes() << "/3";
        if (student.isLocked(system_.simulatedNow())) {
            std::cout << " | LOCKED until " << SimulatedClock::dateTime(student.lockUntil());
        }
        std::cout << '\n';
    }
}

void ConsoleUI::showLockedAccounts() {
    bool foundAny = false;
    for (const Student& student : system_.students()) {
        if (!student.isLocked(system_.simulatedNow())) continue;
        foundAny = true;
        std::cout << student.id() << " | " << student.name() << " | "
                  << student.noShowStrikes() << "/3 strikes | unlocks "
                  << SimulatedClock::dateTime(student.lockUntil()) << '\n';
    }
    if (!foundAny) std::cout << "No accounts are currently locked.\n";
}

void ConsoleUI::showAllBookings() {
    for (const Booking& booking : system_.bookings()) {
        try {
            const BusTrip trip = system_.trip(booking.tripId);
            std::cout << booking.id << " | " << booking.studentId << " | " << booking.tripId
                      << " | seat " << booking.seatNumber << " | "
                      << SimulatedClock::dateTime(trip.departure) << " | "
                      << BusBookingSystem::statusName(booking.status) << '\n';
        } catch (const std::exception& exception) {
            std::cout << booking.id << " | " << booking.studentId << " | invalid trip: "
                      << exception.what() << '\n';
        }
    }
}

void ConsoleUI::clockMenu() {
    while (running_) {
        std::cout << "\nDEMO CLOCK: " << system_.simulatedDateTime() << '\n'
                  << "1. Advance +30 minutes\n"
                  << "2. Advance +2 hours\n"
                  << "3. Advance +7 days\n"
                  << "4. Set custom date\n"
                  << "5. Set custom time\n"
                  << "6. Display current date/time\n"
                  << "0. Return to Admin Menu\n";
        const auto choice = number("Select option: ", 0, 6);
        if (!choice) continue;
        if (*choice == 0) return;
        try {
            if (*choice == 1) system_.advanceClock(30 * 60);
            else if (*choice == 2) system_.advanceClock(2 * 60 * 60);
            else if (*choice == 3) system_.advanceClock(7 * 24 * 60 * 60);
            else if (*choice == 4) {
                const auto date = prompt("Date YYYY-MM-DD: ");
                if (!date || !running_) continue;
                system_.setClock(*date, SimulatedClock::time(system_.simulatedNow()));
            } else if (*choice == 5) {
                const auto time = prompt("Time HH:MM: ");
                if (!time || !running_) continue;
                system_.setClock(SimulatedClock::date(system_.simulatedNow()), *time);
            }
            std::cout << "Simulated time is now " << system_.simulatedDateTime() << ".\n";
        } catch (const std::exception& exception) {
            std::cout << "Clock update failed: " << exception.what() << '\n';
        }
    }
}

void ConsoleUI::resetDemoData() {
    const auto confirmation = prompt(
        "This restores the original demo accounts/bookings and removes demo changes. Type YES: ");
    if (!confirmation || uppercase(*confirmation) != "YES") {
        std::cout << "Reset cancelled.\n";
        return;
    }
    try {
        system_.resetDemoData();
        currentStudentId_.clear();
        std::cout << "Demo data reset. Simulated time: " << system_.simulatedDateTime() << ".\n";
    } catch (const std::exception& exception) {
        std::cout << "Reset failed: " << exception.what() << '\n';
    }
}
