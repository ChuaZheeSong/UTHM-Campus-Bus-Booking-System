#include "BusBooking.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

class TestSuite {
public:
    void check(bool passed, const std::string& message) {
        ++total_;
        if (!passed) {
            ++failed_;
            std::cerr << "  FAIL: " << message << '\n';
        }
    }

    template <typename Function>
    void throws(Function function, const std::string& message) {
        bool didThrow = false;
        try {
            function();
        } catch (const std::exception&) {
            didThrow = true;
        }
        check(didThrow, message);
    }

    void group(const std::string& name, const std::function<void()>& test) {
        const int before = failed_;
        try {
            test();
        } catch (const std::exception& exception) {
            ++failed_;
            std::cerr << "  FAIL: unexpected exception: " << exception.what() << '\n';
        }
        std::cout << name << " : " << (failed_ == before ? "PASS" : "FAIL") << '\n';
    }

    int total() const { return total_; }
    int failed() const { return failed_; }

private:
    int total_ = 0;
    int failed_ = 0;
};

class TemporaryData {
public:
    TemporaryData() {
        const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
            ("uthm-bus-test-" + std::to_string(ticks));
    }

    ~TemporaryData() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

std::string timeBeforeDeparture(int minutesBefore) {
    const int departure = 8 * 60;
    const int value = departure - minutesBefore;
    const int hour = value / 60;
    const int minute = value % 60;
    std::string result = hour < 10 ? "0" : "";
    result += std::to_string(hour) + ":";
    if (minute < 10) result += '0';
    result += std::to_string(minute);
    return result;
}

void testRoutesAndSchedule(TestSuite& tests) {
    TemporaryData data;
    BusBookingSystem system(data.path());
    const auto routes = system.routes();
    const auto stops = system.campusStops();
    tests.check(routes.size() == 4, "four residential routes are seeded");
    tests.check(stops.size() == 11, "all requested campus stops are present");
    tests.check(system.simulatedDateTime() == "2026-12-11 07:30 MYT",
                "first-run clock uses the requested demo timestamp");
    const auto trips = system.tripsForDate("2026-12-11");
    tests.check(trips.size() == 368, "four routes and two directions have 46 trips each");
    bool everyTripCorrect = true;
    for (const BusTrip& trip : trips) {
        everyTripCorrect = everyTripCorrect && trip.capacity == 40 &&
            (trip.arrival - trip.departure) / 60 >= 10 &&
            (trip.arrival - trip.departure) / 60 <= 25;
    }
    tests.check(everyTripCorrect, "trip capacity and configured duration assumptions are valid");

    const std::string routeId = "KKTF";
    const std::string date = "2026-12-11";
    std::vector<BusTrip> routeTrips;
    for (const BusTrip& trip : trips) {
        if (trip.routeId == routeId && trip.direction == TripDirection::ToCampus) {
            routeTrips.push_back(trip);
        }
    }
    tests.check(routeTrips.size() == 46, "one directional route has 46 daily departures");
    bool regularSpacing = true;
    for (std::size_t i = 1; i < routeTrips.size(); ++i) {
        regularSpacing = regularSpacing &&
            routeTrips[i].departure - routeTrips[i - 1].departure == 20 * 60;
    }
    tests.check(regularSpacing, "departure frequency is exactly 20 minutes");
    tests.check(SimulatedClock::time(routeTrips.front().departure) == "07:00" &&
                SimulatedClock::time(routeTrips.back().departure) == "22:00",
                "schedule includes the 07:00 and 22:00 endpoints");
    tests.check(routeTrips.front().origin == routes.front().college &&
                routeTrips.front().destination == "Main Campus",
                "outbound trip direction is explicit");

    struct StopPair {
        const char* routeId;
        const char* stop;
    };
    const StopPair examples[] = {
        {"KKTF", "FKMP"}, {"KKTDI", "Library (PTTA)"},
        {"PERWIRA", "FPTV"}, {"TAMANU", "Dewan Sultan Ibrahim (DSI)"}
    };
    int number = 1;
    for (const StopPair& example : examples) {
        const auto route = std::find_if(routes.begin(), routes.end(),
            [&](const Route& item) { return item.id == example.routeId; });
        const std::string outboundId = date + "-" + example.routeId + "-TOC-0800";
        const std::string inboundId = date + "-" + example.routeId + "-TOH-0800";
        const int outboundSeat = std::string(example.routeId) == "KKTF" ? 40 : 1;
        const std::string outboundStudent = "RT00000" + std::to_string(number++);
        const Booking outbound = system.bookSeat(outboundStudent, "Route Pair Test",
            outboundId, route->college, example.stop, outboundSeat);
        const std::string inboundStudent = "RT00000" + std::to_string(number++);
        const Booking inboundBooking = system.bookSeat(inboundStudent, "Route Pair Test",
            inboundId, example.stop, route->college, 1);
        tests.check(outbound.pickup == route->college && outbound.destination == example.stop &&
                    inboundBooking.pickup == example.stop &&
                    inboundBooking.destination == route->college,
                    std::string("outbound and return stop pair works for ") + example.routeId);
    }

    const std::string inboundId = date + "-KKTDI-TOH-0740";
    const BusTrip inbound = system.trip(inboundId);
    tests.check(inbound.direction == TripDirection::ToCollege &&
                inbound.origin == "Main Campus" &&
                inbound.destination == "Kolej Kediaman Tun Dr. Ismail (KKTDI)",
                "return route supports campus-to-college direction");

    tests.throws([&] { (void)system.tripsForDate("2026-02-30"); },
                 "impossible calendar date is rejected");
    tests.throws([] { (void)SimulatedClock::parse("2026-12-11", "25:00"); },
                 "invalid clock time is rejected");
}

void testSeedAndSeatAllocation(TestSuite& tests) {
    TemporaryData data;
    BusBookingSystem system(data.path());
    const std::string tripId = "2026-12-11-KKTF-TOC-0800";
    const BusTrip trip = system.trip(tripId);
    tests.check(trip.occupiedSeats.size() == 39 && trip.availableSeats() == 1,
                "nearly-full demonstration bus has 39 persisted active bookings");
    const auto openSeats = system.availableSeats(tripId);
    tests.check(openSeats.size() == 1 && openSeats.front() == 40,
                "only actual open seat 40 is offered");

    const Booking booking = system.bookSeat(" ai230001 ", "Demo User", tripId,
        "Kolej Kediaman Tun Fatimah (KKTF)", "FKMP", 40);
    tests.check(booking.seatNumber == 40 && booking.status == BookingStatus::Confirmed,
                "student can book the final seat");
    tests.check(system.trip(tripId).availableSeats() == 0,
                "available seat count updates immediately");
    tests.check(SimulatedClock::time(system.nextAvailableTrip(tripId).departure) == "08:20",
                "full bus points to the next available departure on the same route");
    tests.throws([&] {
        (void)system.bookSeat("XY000001", "Full Bus Test", tripId,
            "Kolej Kediaman Tun Fatimah (KKTF)", "FKMP", 40);
    }, "occupied seat/full bus rejects another booking");
    tests.throws([&] {
        (void)system.bookSeat("DM000001", "Duplicate Test", tripId,
            "Kolej Kediaman Tun Fatimah (KKTF)", "FKMP", 1);
    }, "duplicate active booking by same student is rejected");
    const BusTrip next = system.nextAvailableTrip(tripId);
    tests.check(next.routeId == "KKTF" && next.direction == TripDirection::ToCampus &&
                next.departure > trip.departure && next.availableSeats() == 40,
                "full-bus alternative is the next available shared route trip");
    tests.throws([&] {
        (void)system.bookSeat("XY000002", "Wrong Stop", next.id,
            "Kolej Kediaman Tun Fatimah (KKTF)", "Not a Campus Stop", 1);
    }, "unconfigured campus stops are rejected");
    tests.throws([&] {
        (void)system.bookSeat("X1", "Invalid ID", next.id,
            "Kolej Kediaman Tun Fatimah (KKTF)", "FKMP", 1);
    }, "malformed student IDs are rejected");
}

void testCancellationBoundaries(TestSuite& tests) {
    const std::vector<int> allowed{120, 90, 60};
    const std::vector<int> denied{59, 30, 0, -1};
    for (int remaining : allowed) {
        TemporaryData data;
        BusBookingSystem system(data.path());
        system.setClock("2026-12-11", "05:00");
        const Booking booking = system.bookSeat("AI230001", "Boundary Tester",
            "2026-12-11-KKTF-TOC-0800",
            "Kolej Kediaman Tun Fatimah (KKTF)", "FKMP", 40);
        system.setClock("2026-12-11", timeBeforeDeparture(remaining));
        tests.check(system.cancelBooking("AI230001", booking.id).status == BookingStatus::Cancelled,
                    "cancellation is allowed at " + std::to_string(remaining) + " minutes");
    }
    for (int remaining : denied) {
        TemporaryData data;
        BusBookingSystem system(data.path());
        system.setClock("2026-12-11", "05:00");
        const Booking booking = system.bookSeat("AI230001", "Boundary Tester",
            "2026-12-11-KKTF-TOC-0800",
            "Kolej Kediaman Tun Fatimah (KKTF)", "FKMP", 40);
        system.setClock("2026-12-11", remaining < 0 ? "08:01" : timeBeforeDeparture(remaining));
        tests.throws([&] { (void)system.cancelBooking("AI230001", booking.id); },
                     "cancellation is rejected at " + std::to_string(remaining) + " minutes");
    }

    TemporaryData partialMinuteData;
    BusBookingSystem partialMinuteSystem(partialMinuteData.path());
    partialMinuteSystem.setClock("2026-12-11", "05:00");
    const Booking partialMinuteBooking = partialMinuteSystem.bookSeat("AI230001", "Boundary Tester",
        "2026-12-11-KKTF-TOC-0800",
        "Kolej Kediaman Tun Fatimah (KKTF)", "FKMP", 40);
    partialMinuteSystem.setClock("2026-12-11", "07:00");
    partialMinuteSystem.advanceClock(30);
    bool reportsSeconds = false;
    try {
        (void)partialMinuteSystem.cancelBooking("AI230001", partialMinuteBooking.id);
    } catch (const std::invalid_argument& exception) {
        reportsSeconds = std::string(exception.what()).find("59 minutes 30 seconds") !=
            std::string::npos;
    }
    tests.check(reportsSeconds,
                "rejection reports the actual remaining time including seconds");
    tests.check(SimulatedClock::duration(7 * 86400) == "7 days" &&
                SimulatedClock::duration(-90) == "1 minute 30 seconds ago",
                "duration formatting handles full days and elapsed time");

    TemporaryData data;
    BusBookingSystem system(data.path());
    const std::string tripId = "2026-12-11-KKTF-TOC-0800";
    system.setClock("2026-12-11", "05:00");
    const Booking original = system.bookSeat("AI230001", "Seat Reuse",
        tripId, "Kolej Kediaman Tun Fatimah (KKTF)", "FKMP", 40);
    system.setClock("2026-12-11", "07:00");
    const Booking cancelled = system.cancelBooking("AI230001", original.id);
    const auto seats = system.availableSeats(tripId);
    tests.check(cancelled.seatNumber == 40 &&
                std::find(seats.begin(), seats.end(), 40) != seats.end(),
                "cancelled exact seat is immediately released at the 60-minute boundary");
    const Booking replacement = system.bookSeat("XY000001", "Seat Reuse Two",
        tripId, "Kolej Kediaman Tun Fatimah (KKTF)", "FKMP", 40);
    tests.check(replacement.seatNumber == 40,
                "another student can immediately reserve the exact released seat");
}

void testAttendanceAndLocks(TestSuite& tests) {
    TemporaryData data;
    const std::string tripId = "2026-12-11-KKTDI-TOC-0720";
    {
        BusBookingSystem system(data.path());
        const Student locked = system.studentStatus("CD230025");
        tests.check(locked.isLocked(system.simulatedNow()) && locked.noShowStrikes() == 3,
                    "pre-seeded locked account is locked at initial demo time");
        tests.check(locked.lockUntil() == SimulatedClock::parse("2026-12-18", "07:30"),
                    "pre-seeded account lock expires exactly seven days later");
        const auto scheduled = "2026-12-18-KKTF-TOC-0800";
        tests.throws([&] {
            (void)system.bookSeat("CD230025", "Locked", scheduled,
                "Kolej Kediaman Tun Fatimah (KKTF)", "FKMP", 1);
        }, "locked student cannot make a new booking");

        const auto results = system.processAttendance(tripId, {"DE230011", "de230011"});
        tests.check(results.size() == 2,
                    "duplicate boarded IDs are deduplicated and both bookings processed");
        bool thirdStrikeLocked = false;
        bool presentBoarded = false;
        for (const AttendanceResult& result : results) {
            if (result.studentId == "DE230010") {
                thirdStrikeLocked = result.status == BookingStatus::NoShow &&
                    result.strikes == 3 &&
                    result.lockUntil == system.simulatedNow() + 7 * 24 * 60 * 60;
            } else if (result.studentId == "DE230011") {
                presentBoarded = result.status == BookingStatus::Boarded;
            }
        }
        tests.check(thirdStrikeLocked, "third no-show creates an exact seven-day lock");
        tests.check(presentBoarded, "boarded passenger is recorded as BOARDED");
        tests.throws([&] { (void)system.processAttendance(tripId, {}); },
                     "attendance cannot be processed twice");
        tests.throws([&] {
            (void)system.processAttendance("2026-12-11-KKTF-TOC-0800", {"AI230001"});
        }, "attendance before trip departure is rejected");
        tests.throws([&] {
            (void)system.processAttendance("2026-12-11-KKTF-TOC-0720", {"ZZ999999"});
        }, "unknown boarded student ID is rejected");
        tests.throws([&] {
            (void)system.processAttendance("2026-12-11-KKTF-TOC-0720", {"bad"});
        }, "malformed boarded student ID is rejected");
    }
    {
        BusBookingSystem restarted(data.path());
        const auto results = restarted.bookingsForTrip(tripId);
        bool persistedStatuses = false;
        for (const Booking& booking : results) {
            if (booking.studentId == "DE230010") persistedStatuses |= booking.status == BookingStatus::NoShow;
            if (booking.studentId == "DE230011") persistedStatuses |= booking.status == BookingStatus::Boarded;
        }
        tests.check(persistedStatuses, "attendance booking states survive application restart");
        tests.throws([&] { (void)restarted.processAttendance(tripId, {}); },
                     "processed-trip flag survives application restart");
        const Student stillLocked = restarted.studentStatus("DE230010");
        tests.check(stillLocked.isLocked(restarted.simulatedNow()),
                    "newly locked student remains locked after restart");
        restarted.setClock("2026-12-18", "07:30");
        const Student unlocked = restarted.studentStatus("DE230010");
        tests.check(!unlocked.isLocked(restarted.simulatedNow()) &&
                    unlocked.noShowStrikes() == 0 && unlocked.lockUntil() == 0,
                    "student automatically unlocks and strikes reset at expiry boundary");
        const Booking newBooking = restarted.bookSeat("DE230010", "Unlocked",
            "2026-12-18-KKTF-TOC-0800",
            "Kolej Kediaman Tun Fatimah (KKTF)", "FKMP", 1);
        tests.check(newBooking.status == BookingStatus::Confirmed,
                    "student can book again after automatic unlocking");
    }
}

void testPersistenceAndClock(TestSuite& tests) {
    TemporaryData data;
    const std::string tripId = "2026-12-11-KKTF-TOC-0900";
    std::string bookingId;
    {
        BusBookingSystem system(data.path());
        tests.check(std::filesystem::exists(data.path() / "routes.csv") &&
                    std::filesystem::exists(data.path() / "trips.csv") &&
                    std::filesystem::exists(data.path() / "students.csv") &&
                    std::filesystem::exists(data.path() / "bookings.csv") &&
                    std::filesystem::exists(data.path() / "settings.csv"),
                    "all required CSV data files are created on first run");
        const Student saved = system.registerStudent("xy000001", "Student, \"Quoted\"");
        tests.check(saved.id() == "XY000001", "student IDs are trimmed and normalized");
        const Booking booking = system.bookSeat("XY000001", "Student, \"Quoted\"",
            tripId, "Kolej Kediaman Tun Fatimah (KKTF)", "Library (PTTA)", 40);
        bookingId = booking.id;
        system.advanceClock(30 * 60);
    }
    {
        BusBookingSystem restarted(data.path());
        const Student student = restarted.studentStatus("XY000001");
        tests.check(student.name() == "Student, \"Quoted\"",
                    "CSV quoting preserves commas and escaped quotes in names");
        const auto bookings = restarted.bookingsForStudent("XY000001");
        tests.check(bookings.size() == 1 && bookings.front().id == bookingId &&
                    bookings.front().seatNumber == 40,
                    "booking ID and seat assignment survive restart");
        tests.check(restarted.simulatedDateTime() == "2026-12-11 08:00 MYT",
                    "advanced simulated clock survives restart");
        const Booking cancelled = restarted.cancelBooking("XY000001", bookingId);
        tests.check(cancelled.status == BookingStatus::Cancelled,
                    "cancellation status is persisted");
    }
    {
        BusBookingSystem restarted(data.path());
        tests.check(restarted.bookingsForStudent("XY000001").front().status == BookingStatus::Cancelled,
                    "cancelled booking remains cancelled after restart");
        tests.check(restarted.trip(tripId).availableSeats() == 40,
                    "seat occupancy is reconstructed from valid active bookings");
        restarted.resetDemoData();
        tests.check(restarted.simulatedDateTime() == "2026-12-11 07:30 MYT" &&
                    restarted.trip("2026-12-11-KKTF-TOC-0800").availableSeats() == 1,
                    "demo reset restores initial clock and 39/40 seat occupancy");
    }

    TemporaryData malformed;
    {
        BusBookingSystem system(malformed.path());
    }
    {
        std::ofstream output(malformed.path() / "students.csv", std::ios::trunc);
        output << "student_id,name,no_show_strikes,lock_until\n";
        output << "AI230001,\"unterminated,0,0\n";
    }
    tests.throws([&] { BusBookingSystem system(malformed.path()); },
                 "malformed CSV records fail explicitly instead of being silently loaded");
}

void testAttendanceEdgeCases(TestSuite& tests) {
    TemporaryData data;
    BusBookingSystem system(data.path());
    const std::string tripId = "2026-12-11-KKTF-TOC-0900";
    system.setClock("2026-12-11", "06:00");
    const Booking booking = system.bookSeat("AI230001", "Cancelled Attendee",
        tripId, "Kolej Kediaman Tun Fatimah (KKTF)", "FKMP", 1);
    system.setClock("2026-12-11", "07:00");
    system.cancelBooking("AI230001", booking.id);
    system.setClock("2026-12-11", "09:00");
    const auto outcomes = system.processAttendance(tripId, {});
    tests.check(outcomes.empty(),
                "empty boarded list is safely accepted when trip has no confirmed bookings");
    tests.check(system.studentStatus("AI230001").noShowStrikes() == 0,
                "cancelled booking is ignored by attendance and no-show penalties");
}

void testInputAndConfiguration(TestSuite& tests) {
    tests.check(BusBookingSystem::validStudentId("AI230001") &&
                !BusBookingSystem::validStudentId("A1234567") &&
                !BusBookingSystem::validStudentId("AI23001"),
                "student ID pattern requires two letters and six digits");
    tests.check(BusBookingSystem::normalizeStudentId("  de230010 ") == "DE230010",
                "student ID normalization trims and uppercases");
    tests.check(DriverAdmin().authenticate("2468") &&
                !DriverAdmin().authenticate("0000"),
                "admin demonstration PIN authenticates only the configured value");
    tests.throws([] { (void)SimulatedClock::parse("2026-13-01", "07:30"); },
                 "invalid month is rejected");
    tests.throws([] { (void)SimulatedClock::parse("2026-12-11", "7:30"); },
                 "invalid time format is rejected");
    tests.throws([] { (void)SimulatedClock::parse("2026-12-11", "07:60"); },
                 "invalid minute is rejected");
    tests.throws([] {
        TemporaryData data;
        BusBookingSystem system(data.path());
        (void)system.registerStudent("ZZ000001", "Invalid\nName");
    }, "multi-line student names are rejected");
}

} // namespace

int main() {
    TestSuite tests;
    std::cout << "=============================================\n"
              << " UTHM CAMPUS BUS BOOKING SYSTEM TEST RESULTS\n"
              << "=============================================\n";
    tests.group("Route and Schedule Tests", [&] { testRoutesAndSchedule(tests); });
    tests.group("Booking and Seat Allocation Tests", [&] { testSeedAndSeatAllocation(tests); });
    tests.group("Cancellation Boundary Tests", [&] { testCancellationBoundaries(tests); });
    tests.group("Attendance and Account Lock Tests", [&] { testAttendanceAndLocks(tests); });
    tests.group("Attendance Edge Case Tests", [&] { testAttendanceEdgeCases(tests); });
    tests.group("Persistence and Clock Tests", [&] { testPersistenceAndClock(tests); });
    tests.group("Input and Admin Tests", [&] { testInputAndConfiguration(tests); });
    std::cout << "\nTotal Assertions : " << tests.total()
              << "\nPassed           : " << tests.total() - tests.failed()
              << "\nFailed           : " << tests.failed()
              << "\nOVERALL RESULT   : " << (tests.failed() == 0 ? "PASS" : "FAIL")
              << "\n=============================================\n";
    return tests.failed() == 0 ? 0 : 1;
}
