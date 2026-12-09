#include "BusBooking.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

class TestSuite {
public:
    void check(bool passed, const std::string& description) {
        if (passed) {
            ++passed_;
            std::cout << "PASS " << description << '\n';
        } else {
            ++failed_;
            std::cerr << "FAIL " << description << '\n';
        }
    }

    template <typename Operation>
    bool throws(Operation operation) {
        try {
            operation();
        } catch (const std::exception&) {
            return true;
        }
        return false;
    }

    int finish() const {
        std::cout << passed_ << " passed, " << failed_ << " failed\n";
        return failed_ == 0 ? 0 : 1;
    }

private:
    int passed_ = 0;
    int failed_ = 0;
};

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
            ("uthm-pagoh-tests-" + std::to_string(now));
    }

    ~TemporaryDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    const std::filesystem::path& path() const {
        return path_;
    }

private:
    std::filesystem::path path_;
};

void testPagohTimetable(TestSuite& tests, const std::filesystem::path& dataPath) {
    BusBookingSystem system(dataPath);
    const auto routes = system.routes();
    tests.check(routes.size() == 1 && routes.front().id == "PAGOH" &&
        routes.front().college == "Kolej Kediaman Pagoh" &&
        routes.front().campusStops ==
            std::vector<std::string>{"Masjid Haji Muhammad Yassin"},
        "default route uses only repository-backed Pagoh locations");

    const auto friday = system.tripsForDate("2026-12-11");
    tests.check(friday.size() == 120,
        "Friday timetable returns both directions and the six Solat Jumaat services");
    const auto firstTrip = system.trip("2026-12-11-BAS1-0730");
    const auto nextTrip = system.trip("2026-12-11-BAS1-0745");
    tests.check(SimulatedClock::time(firstTrip.departure) == "07:30" &&
        SimulatedClock::time(nextTrip.departure) == "07:45" &&
        SimulatedClock::time(nextTrip.arrival) == "08:10" &&
        firstTrip.busId == "BAS 1",
        "Pagoh bus timetable preserves listed departures and calculates 25-minute arrival");
    const auto returnTrip = system.trip("2026-12-11-BAS1-0730-RETURN");
    tests.check(returnTrip.direction == TripDirection::ToCollege &&
        returnTrip.origin == "Masjid Haji Muhammad Yassin" &&
        returnTrip.destination == "Kolej Kediaman Pagoh",
        "reverse journey uses the Pagoh residential college and destination");

    const auto thursday = system.tripsForDate("2026-12-10");
    tests.check(thursday.size() == 120 &&
        SimulatedClock::time(system.trip("2026-12-10-BAS6-2300").departure) == "23:00",
        "Monday-to-Thursday timetable includes its final 23:00 service");
    tests.check(system.tripsForDate("2026-12-12").empty() &&
        system.tripsForDate("2026-12-13").empty(),
        "no trips are invented for the weekend");
    tests.check(system.trip("2026-12-11-BAS1-1230-SOLAT").id !=
        system.trip("2026-12-11-BAS1-1230-SOLAT-RETURN").id,
        "special Friday departures have unique outbound and return trip IDs");
}

void testBookingAndPersistence(TestSuite& tests, const std::filesystem::path& dataPath) {
    const std::string tripId = "2026-12-11-BAS1-0745";
    {
        BusBookingSystem system(dataPath);
        tests.check(system.trip(tripId).availableSeats() == 1,
                    "seed data has 39 persisted passengers and one available seat");
        const Booking booking = system.bookSeat("AI230001", "Demo Student One", tripId,
            "Kolej Kediaman Pagoh", "Masjid Haji Muhammad Yassin", 40);
        tests.check(booking.seatNumber == 40 &&
            system.trip(tripId).availableSeats() == 0,
            "successful booking atomically takes the final seat");
        tests.check(tests.throws([&] {
            system.bookSeat("AI230001", "Demo Student One", tripId,
                "Kolej Kediaman Pagoh", "Masjid Haji Muhammad Yassin", 39);
        }), "duplicate active booking by one student is rejected");
        tests.check(tests.throws([&] {
            system.bookSeat("DE230011", "Attendance Demo Student", tripId,
                "Kolej Kediaman Pagoh", "Masjid Haji Muhammad Yassin", 40);
        }), "occupied seat cannot be booked by another student");
        system.registerStudent("AI230099", "Persistent Student");
        system.bookSeat("AI230099", "Persistent Student", "2026-12-11-BAS1-1015",
            "Kolej Kediaman Pagoh", "Masjid Haji Muhammad Yassin", 1);
        system.advanceClock(600);
    }
    {
        BusBookingSystem restarted(dataPath);
        tests.check(restarted.trip(tripId).availableSeats() == 0 &&
            restarted.studentStatus("AI230099").name() == "Persistent Student" &&
            restarted.bookingsForStudent("AI230099").size() == 1 &&
            SimulatedClock::time(restarted.simulatedNow()) == "07:40",
            "SQLite preserves accounts, bookings, seats, and simulated time after restart");
    }
    tests.check(std::filesystem::exists(dataPath / "uthm_bus.sqlite3") &&
        !std::filesystem::exists(dataPath / "bookings.csv"),
        "server persistence uses a SQLite database rather than booking CSV files");
}

void testCancellationAttendanceAndConcurrency(
    TestSuite& tests, const std::filesystem::path& dataPath) {
    BusBookingSystem system(dataPath);
    const Booking exactBoundary = system.bookSeat("AI230001", "Demo Student One",
        "2026-12-11-BAS1-1015", "Kolej Kediaman Pagoh",
        "Masjid Haji Muhammad Yassin", 1);
    system.setClock("2026-12-11", "09:15");
    const Booking cancelled = system.cancelBooking("AI230001", exactBoundary.id);
    tests.check(cancelled.status == BookingStatus::Cancelled &&
        system.trip(exactBoundary.tripId).availableSeats() == 40,
        "cancellation is allowed at exactly 60 minutes and releases its seat");

    const Booking tooLate = system.bookSeat("AI230002", "Demo Student Two",
        "2026-12-11-BAS2-1030", "Kolej Kediaman Pagoh",
        "Masjid Haji Muhammad Yassin", 1);
    system.setClock("2026-12-11", "09:31");
    tests.check(tests.throws([&] { system.cancelBooking("AI230002", tooLate.id); }),
        "cancellation is rejected with only 59 minutes remaining");

    system.setClock("2026-12-11", "08:55");
    const auto attendance = system.processAttendance(
        "2026-12-11-BAS2-0830", {"DE230011"});
    const auto absent = std::find_if(attendance.begin(), attendance.end(),
        [](const AttendanceResult& item) { return item.studentId == "DE230010"; });
    tests.check(attendance.size() == 2 && absent != attendance.end() &&
        absent->status == BookingStatus::NoShow &&
        system.studentStatus("DE230010").isLocked(system.simulatedNow()),
        "attendance persists a third no-show strike and seven-day lock");
    tests.check(tests.throws([&] {
        (void)system.processAttendance("2026-12-11-BAS2-0830", {"DE230010"});
    }), "attendance processing is idempotency-protected");

    system.setClock("2026-12-18", "07:30");
    const Student unlocked = system.studentStatus("CD230025");
    tests.check(!unlocked.isLocked(system.simulatedNow()) && unlocked.noShowStrikes() == 0,
        "expired account lock clears the strike count when next checked");

    system.setClock("2026-12-11", "07:30");
    const std::string raceTrip = "2026-12-11-BAS3-1045";
    system.registerStudent("AI230098", "Concurrent Student");
    auto reserve = [&](const std::string& id) {
        try {
            (void)system.bookSeat(id, id == "AI230001" ? "Demo Student One" :
                "Concurrent Student", raceTrip, "Kolej Kediaman Pagoh",
                "Masjid Haji Muhammad Yassin", 40);
            return true;
        } catch (const std::exception&) {
            return false;
        }
    };
    auto first = std::async(std::launch::async, reserve, "AI230001");
    auto second = std::async(std::launch::async, reserve, "AI230098");
    tests.check(static_cast<int>(first.get()) + static_cast<int>(second.get()) == 1,
        "simultaneous reservations cannot claim the same trip seat");
}

void testDemoReset(TestSuite& tests, const std::filesystem::path& dataPath) {
    BusBookingSystem system(dataPath);
    system.bookSeat("AI230001", "Demo Student One", "2026-12-11-BAS1-1015",
        "Kolej Kediaman Pagoh", "Masjid Haji Muhammad Yassin", 1);
    system.resetDemoData();
    tests.check(system.bookingsForStudent("AI230001").empty() &&
        system.simulatedDateTime() == "2026-12-11 07:30 MYT",
        "demo reset restores the deterministic Pagoh timetable state");
}

} // namespace

int main() {
    std::cout.setf(std::ios::unitbuf);
    TestSuite tests;
    TemporaryDirectory scheduleDirectory;
    TemporaryDirectory persistenceDirectory;
    TemporaryDirectory rulesDirectory;
    TemporaryDirectory resetDirectory;

    testPagohTimetable(tests, scheduleDirectory.path());
    testBookingAndPersistence(tests, persistenceDirectory.path());
    testCancellationAttendanceAndConcurrency(tests, rulesDirectory.path());
    testDemoReset(tests, resetDirectory.path());
    return tests.finish();
}
