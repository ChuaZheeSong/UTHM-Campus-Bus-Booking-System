#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#include "BusBooking.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>

namespace {

std::tm malaysiaTm(std::time_t timestamp) {
    std::time_t malaysiaTime = timestamp + 8 * 60 * 60;
    std::tm value = {};
#ifdef _WIN32
    gmtime_s(&value, &malaysiaTime);
#else
    gmtime_r(&malaysiaTime, &value);
#endif
    return value;
}

}

Student::Student() : strikes(0), lockUntil(0) {}
Student::Student(const std::string& id, const std::string& name)
    : id(id), name(name), strikes(0), lockUntil(0) {}

bool Student::isLocked(std::time_t now) const {
    return lockUntil > now;
}

Ticket::Ticket() : tripId(0), seatNumber(0), active(false), boarded(false),
                   penaltyProcessed(false) {}
Ticket::Ticket(const std::string& studentId, int tripId, int seatNumber)
    : studentId(studentId), tripId(tripId), seatNumber(seatNumber),
      active(true), boarded(false), penaltyProcessed(false) {}

BusTrip::BusTrip() : id(0), departure(0), arrival(0), capacity(40) {}
BusTrip::BusTrip(int id, const std::string& routeName, const std::string& from,
                 const std::string& to, std::time_t departure,
                 std::time_t arrival, int capacity)
    : id(id), routeName(routeName), pickup(from), dropOff(to),
      departure(departure), arrival(arrival), capacity(capacity),
      occupiedSeats(capacity, false) {}

BusBookingSystem::BusBookingSystem(const std::string& dataFile)
    : dataFile(dataFile) {
    seedData();
    loadData();
    applyTicketsToTrips();
}

std::time_t BusBookingSystem::makeTime(int year, int month, int day,
                                       int hour, int minute) {
    std::tm value = {};
    value.tm_year = year - 1900;
    value.tm_mon = month - 1;
    value.tm_mday = day;
    value.tm_hour = hour;
    value.tm_min = minute;
    value.tm_sec = 0;
#ifdef _WIN32
    return _mkgmtime(&value) - 8 * 60 * 60;
#else
    return timegm(&value) - 8 * 60 * 60;
#endif
}

std::string BusBookingSystem::formatTime(std::time_t value) {
    std::tm timeValue = malaysiaTm(value);
    char buffer[6];
    std::strftime(buffer, sizeof(buffer), "%H:%M", &timeValue);
    return buffer;
}

std::string BusBookingSystem::formatDate(std::time_t value) {
    std::tm timeValue = malaysiaTm(value);
    char buffer[11];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%d", &timeValue);
    return buffer;
}

void BusBookingSystem::seedData() {
    std::time_t now = std::time(nullptr);
    std::tm today = malaysiaTm(now);
    int year = today.tm_year + 1900;
    int month = today.tm_mon + 1;
    int day = today.tm_mday;

    trips.clear();
    int id = 1001;

    struct ScheduleEntry { int hour; int minute; };
    if (today.tm_wday >= 1 && today.tm_wday <= 4) {
        const ScheduleEntry schedules[6][10] = {
            {{7,30},{7,45},{8,0},{9,30},{10,15},{11,30},{13,15},{13,45},{15,45},{17,15}},
            {{7,30},{7,45},{8,15},{9,45},{10,30},{11,45},{13,30},{14,0},{16,0},{17,45}},
            {{7,30},{7,45},{8,30},{9,45},{10,45},{12,0},{13,30},{14,15},{16,0},{18,0}},
            {{7,30},{7,45},{8,45},{10,0},{11,0},{12,30},{13,30},{14,45},{16,15},{18,30}},
            {{7,30},{7,45},{9,15},{10,0},{11,15},{12,45},{13,45},{15,15},{17,0},{19,0}},
            {{15,30},{16,30},{17,30},{18,30},{19,30},{19,45},{20,15},{21,15},{22,30},{23,0}}
        };

        for (int bus = 0; bus < 6; ++bus) {
            for (int i = 0; i < 10; ++i) {
                int hour = schedules[bus][i].hour;
                int minute = schedules[bus][i].minute;
                std::time_t departure = makeTime(year, month, day, hour, minute);
                std::time_t arrival = departure + 25 * 60;
                trips.push_back(BusTrip(id++, "BAS " + std::to_string(bus + 1),
                                        "Kolej Kediaman Pagoh",
                                        "Masjid Haji Muhammad Yassin",
                                        departure, arrival, 40));
            }
        }
    } else if (today.tm_wday == 5) {
        const ScheduleEntry schedules[6][9] = {
            {{7,30},{7,45},{8,15},{10,15},{12,15},{14,30},{15,15},{16,30},{18,15}},
            {{7,30},{7,45},{8,30},{10,30},{12,15},{14,30},{15,45},{16,30},{18,45}},
            {{7,30},{7,45},{8,45},{10,45},{12,15},{14,30},{16,30},{17,30},{19,0}},
            {{7,30},{7,45},{9,15},{11,15},{12,15},{14,30},{16,30},{17,30},{19,0}},
            {{7,30},{7,45},{9,30},{11,30},{12,15},{14,30},{16,30},{17,30},{19,0}},
            {{7,30},{7,45},{9,45},{11,45},{12,15},{14,30},{16,30},{17,30},{19,0}}
        };

        for (int bus = 0; bus < 6; ++bus) {
            for (int i = 0; i < 9; ++i) {
                int hour = schedules[bus][i].hour;
                int minute = schedules[bus][i].minute;
                std::time_t departure = makeTime(year, month, day, hour, minute);
                std::time_t arrival = departure + 25 * 60;
                trips.push_back(BusTrip(id++, "BAS " + std::to_string(bus + 1),
                                        "Kolej Kediaman Pagoh",
                                        "Masjid Haji Muhammad Yassin",
                                        departure, arrival, 40));
            }
        }
        for (int bus = 1; bus <= 6; ++bus) {
            std::time_t departure = makeTime(year, month, day, 12, 30);
            std::time_t arrival = departure + 25 * 60;
            trips.push_back(BusTrip(id++, "BAS " + std::to_string(bus) +
                                        " - Solat Jumaat",
                                    "Kolej Kediaman Pagoh",
                                    "Masjid Haji Muhammad Yassin",
                                    departure, arrival, 40));
        }
    }

    if (students.empty()) {
        students.push_back(Student("AI230001", "Demo Student 1"));
        students.push_back(Student("AI230002", "Demo Student 2"));
        students.push_back(Student("AI230003", "Demo Student 3"));
    }
}

void BusBookingSystem::loadData() {
    std::ifstream input(dataFile.c_str());
    if (!input) return;

    std::string line;
    while (std::getline(input, line)) {
        std::stringstream parts(line);
        std::string type;
        std::getline(parts, type, ',');

        if (type == "STUDENT") {
            std::string id, name, strikesText, lockText;
            std::getline(parts, id, ',');
            std::getline(parts, name, ',');
            std::getline(parts, strikesText, ',');
            std::getline(parts, lockText, ',');

            Student* student = findStudent(id);
            if (student) {
                student->name = name;
                student->strikes = strikesText.empty() ? 0 : std::atoi(strikesText.c_str());
                student->lockUntil = lockText.empty() ? 0 : static_cast<std::time_t>(std::atoll(lockText.c_str()));
            } else {
                Student loadedStudent(id, name);
                loadedStudent.strikes = strikesText.empty() ? 0 : std::atoi(strikesText.c_str());
                loadedStudent.lockUntil = lockText.empty() ? 0 : static_cast<std::time_t>(std::atoll(lockText.c_str()));
                students.push_back(loadedStudent);
            }
        } else if (type == "TICKET") {
            std::string tripText, studentId, seatText, activeText, boardedText,
                        processedText;
            std::getline(parts, tripText, ',');
            std::getline(parts, studentId, ',');
            std::getline(parts, seatText, ',');
            std::getline(parts, activeText, ',');
            std::getline(parts, boardedText, ',');
            std::getline(parts, processedText, ',');

            Ticket ticket(studentId,
                          tripText.empty() ? 0 : std::atoi(tripText.c_str()),
                          seatText.empty() ? 0 : std::atoi(seatText.c_str()));
            ticket.active = activeText != "0";
            ticket.boarded = boardedText == "1";
            ticket.penaltyProcessed = processedText == "1";
            tickets.push_back(ticket);
        }
    }
}

void BusBookingSystem::saveData() {
    std::ofstream output(dataFile.c_str(), std::ios::trunc);
    if (!output) {
        std::cerr << "Unable to save data to " << dataFile << ".\n";
        return;
    }

    for (const Student& student : students) {
        output << "STUDENT," << student.id << ',' << student.name << ','
               << student.strikes << ',' << student.lockUntil << '\n';
    }
    for (const Ticket& ticket : tickets) {
        output << "TICKET," << ticket.tripId << ',' << ticket.studentId << ','
               << ticket.seatNumber << ',' << (ticket.active ? 1 : 0) << ','
               << (ticket.boarded ? 1 : 0) << ','
               << (ticket.penaltyProcessed ? 1 : 0) << '\n';
    }
}

void BusBookingSystem::applyTicketsToTrips() {
    for (BusTrip& trip : trips) {
        std::fill(trip.occupiedSeats.begin(), trip.occupiedSeats.end(), false);
    }
    for (const Ticket& ticket : tickets) {
        if (!ticket.active) continue;
        BusTrip* trip = findTrip(ticket.tripId);
        if (trip && ticket.seatNumber >= 1 &&
            ticket.seatNumber <= trip->capacity) {
            trip->occupiedSeats[ticket.seatNumber - 1] = true;
        }
    }
}

Student* BusBookingSystem::findStudent(const std::string& id) {
    for (Student& student : students) {
        if (student.id == id) return &student;
    }
    return nullptr;
}

const Student* BusBookingSystem::findStudent(const std::string& id) const {
    for (const Student& student : students) {
        if (student.id == id) return &student;
    }
    return nullptr;
}

BusTrip* BusBookingSystem::findTrip(int id) {
    for (BusTrip& trip : trips) {
        if (trip.id == id) return &trip;
    }
    return nullptr;
}

std::vector<Ticket*> BusBookingSystem::findActiveTicketsForTrip(int tripId) {
    std::vector<Ticket*> result;
    for (Ticket& ticket : tickets) {
        if (ticket.tripId == tripId && ticket.active) result.push_back(&ticket);
    }
    return result;
}

void BusBookingSystem::run() {
    int choice = 0;
    while (choice != 3) {
        std::cout << "\n=== UTHM Campus Bus Booking System ===\n";
        std::cout << "1. Student mode\n";
        std::cout << "2. Admin / Driver mode\n";
        std::cout << "3. Exit\n";
        std::cout << "Select: ";
        if (!(std::cin >> choice)) break;

        switch (choice) {
        case 1: studentMenu(); break;
        case 2: adminMenu(); break;
        case 3: saveData(); std::cout << "Saved. Goodbye.\n"; break;
        default: std::cout << "Invalid option.\n";
        }
    }
}

void BusBookingSystem::studentMenu() {
    int choice = 0;
    while (choice != 5) {
        std::cout << "\n--- Student Mode ---\n";
        std::cout << "1. Register / Select student\n";
        std::cout << "2. View daily schedule\n";
        std::cout << "3. Book seat\n";
        std::cout << "4. Cancel ticket\n";
        std::cout << "5. Back\n";
        std::cout << "Select: ";
        if (!(std::cin >> choice)) break;

        switch (choice) {
        case 1: registerOrSelectStudent(); break;
        case 2: showSchedule(); break;
        case 3: bookSeat(); break;
        case 4: cancelTicket(); break;
        case 5: break;
        default: std::cout << "Invalid option.\n";
        }
    }
}

void BusBookingSystem::adminMenu() {
    int choice = 0;
    while (choice != 4) {
        std::cout << "\n--- Admin / Driver Mode ---\n";
        std::cout << "1. View trips\n";
        std::cout << "2. Process no-show passengers\n";
        std::cout << "3. View student penalties\n";
        std::cout << "4. Back\n";
        std::cout << "Select: ";
        if (!(std::cin >> choice)) break;

        if (choice == 1) showSchedule();
        else if (choice == 2) processNoShows();
        else if (choice == 3) {
            std::cout << "\nStudent penalties:\n";
            for (const Student& student : students) {
                std::cout << student.id << " | " << student.name
                          << " | strikes=" << student.strikes;
                if (student.isLocked(std::time(nullptr))) {
                    std::cout << " | LOCKED until "
                              << formatTime(student.lockUntil) << " "
                              << formatDate(student.lockUntil);
                } else {
                    std::cout << " | active";
                }
                std::cout << '\n';
            }
        } else if (choice != 4) {
            std::cout << "Invalid option.\n";
        }
    }
}

void BusBookingSystem::registerOrSelectStudent() {
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
    std::string id, name;
    std::cout << "Student ID: ";
    std::getline(std::cin, id);
    Student* student = findStudent(id);
    if (!student) {
        std::cout << "Name: ";
        std::getline(std::cin, name);
        students.push_back(Student(id, name));
        student = &students.back();
        std::cout << "Student registered.\n";
    } else {
        std::cout << "Selected " << student->name << ".\n";
    }
}

void BusBookingSystem::showSchedule() const {
    std::cout << "\nToday's bus schedule (40 seats per bus):\n";
    for (const BusTrip& trip : trips) {
        int occupied = 0;
        for (bool seat : trip.occupiedSeats) if (seat) ++occupied;
        std::cout << trip.id << " | " << formatTime(trip.departure)
                  << "-" << formatTime(trip.arrival)
                  << " | " << trip.pickup << " -> " << trip.dropOff
                  << " | " << occupied << "/" << trip.capacity << " seats\n";
    }
}

void BusBookingSystem::bookSeat() {
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
    std::string id;
    std::cout << "Student ID: ";
    std::getline(std::cin, id);
    Student* student = findStudent(id);
    if (!student) {
        std::cout << "Student not found. Use Register / Select student first.\n";
        return;
    }
    std::time_t now = std::time(nullptr);
    if (student->isLocked(now)) {
        std::cout << "Booking blocked. Account locked until "
                  << formatDate(student->lockUntil) << " "
                  << formatTime(student->lockUntil) << ".\n";
        return;
    }

    showSchedule();
    int tripId;
    std::cout << "Trip ID: ";
    std::cin >> tripId;
    BusTrip* trip = findTrip(tripId);
    if (!trip) {
        std::cout << "Trip not found.\n";
        return;
    }
    if (trip->departure <= now) {
        std::cout << "Bookings are closed for this departure.\n";
        return;
    }
    for (const Ticket& existing : tickets) {
        if (existing.active && existing.studentId == student->id &&
            existing.tripId == tripId) {
            std::cout << "Student already has an active ticket for this trip.\n";
            return;
        }
    }

    int seatNumber = -1;
    for (int i = 0; i < trip->capacity; ++i) {
        if (!trip->occupiedSeats[i]) {
            seatNumber = i + 1;
            trip->occupiedSeats[i] = true;
            break;
        }
    }
    if (seatNumber == -1) {
        std::cout << "Bus full. No seat is available.\n";
        return;
    }

    tickets.push_back(Ticket(student->id, tripId, seatNumber));
    std::cout << "Booking successful. Ticket: " << tripId
              << "-" << seatNumber << " | Seat " << seatNumber << ".\n";
    saveData();
}

void BusBookingSystem::cancelTicket() {
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
    std::string id;
    std::cout << "Student ID: ";
    std::getline(std::cin, id);
    int tripId;
    std::cout << "Trip ID: ";
    std::cin >> tripId;

    std::time_t now = std::time(nullptr);
    for (Ticket& ticket : tickets) {
        if (ticket.studentId == id && ticket.tripId == tripId && ticket.active) {
            BusTrip* trip = findTrip(tripId);
            if (!trip) {
                std::cout << "Trip not found.\n";
                return;
            }
            if (difftime(trip->departure, now) <= 60 * 60) {
                std::cout << "Cancellation rejected: less than 1 hour remains.\n";
                return;
            }
            ticket.active = false;
            if (ticket.seatNumber >= 1 &&
                ticket.seatNumber <= trip->capacity) {
                trip->occupiedSeats[ticket.seatNumber - 1] = false;
            }
            std::cout << "Cancelled. Seat " << ticket.seatNumber
                      << " is immediately available.\n";
            saveData();
            return;
        }
    }
    std::cout << "Active ticket not found.\n";
}

void BusBookingSystem::processNoShows() {
    int tripId;
    std::cout << "Trip ID: ";
    std::cin >> tripId;
    BusTrip* trip = findTrip(tripId);
    if (!trip) {
        std::cout << "Trip not found.\n";
        return;
    }

    std::vector<std::string> boardedIds;
    std::cout << "Enter boarded Student IDs (type 'done'):\n";
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
    std::string id;
    while (true) {
        std::cout << "Student ID: ";
        std::getline(std::cin, id);
        if (id == "done" || id == "DONE") break;
        boardedIds.push_back(id);
    }

    std::vector<Ticket*> booked = findActiveTicketsForTrip(tripId);
    std::time_t now = std::time(nullptr);
    int strikesAdded = 0;

    for (Ticket* ticket : booked) {
        if (ticket->penaltyProcessed) continue;
        bool boarded = std::find(boardedIds.begin(), boardedIds.end(),
                                 ticket->studentId) != boardedIds.end();
        ticket->boarded = boarded;
        ticket->penaltyProcessed = true;
        if (boarded) continue;

        Student* student = findStudent(ticket->studentId);
        if (!student) continue;
        ++student->strikes;
        ++strikesAdded;
        if (student->strikes >= 3) {
            student->lockUntil = now + 7 * 24 * 60 * 60;
            std::cout << "LOCKED " << student->id << " until "
                      << formatDate(student->lockUntil) << " "
                      << formatTime(student->lockUntil) << ".\n";
        } else {
            std::cout << "Strike " << student->strikes << " for "
                      << student->id << ".\n";
        }
    }

    std::cout << "No-show processing complete. "
              << strikesAdded << " strike(s) issued.\n";
    saveData();
}
