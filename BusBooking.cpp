#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#include "BusBooking.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace {

constexpr std::time_t kMalaysiaOffsetSeconds = 8 * 60 * 60;
constexpr std::time_t kDaySeconds = 24 * 60 * 60;
constexpr std::time_t kCancellationWindowSeconds = 60 * 60;
constexpr int kSeatCapacity = 40;
constexpr int kFirstServiceMinute = 7 * 60;
constexpr int kLastServiceMinute = 22 * 60;
constexpr int kServiceFrequencyMinutes = 20;

std::string trim(const std::string& value) {
    const auto first = std::find_if_not(value.begin(), value.end(),
        [](unsigned char ch) { return std::isspace(ch) != 0; });
    const auto last = std::find_if_not(value.rbegin(), value.rend(),
        [](unsigned char ch) { return std::isspace(ch) != 0; }).base();
    return first < last ? std::string(first, last) : std::string();
}

std::tm utcTm(std::time_t value) {
    std::tm result = {};
#ifdef _WIN32
    if (gmtime_s(&result, &value) != 0) {
        throw std::runtime_error("Unable to convert timestamp.");
    }
#else
    if (gmtime_r(&value, &result) == nullptr) {
        throw std::runtime_error("Unable to convert timestamp.");
    }
#endif
    return result;
}

std::time_t utcTime(std::tm value) {
#ifdef _WIN32
    const std::time_t result = _mkgmtime(&value);
#else
    const std::time_t result = timegm(&value);
#endif
    if (result == static_cast<std::time_t>(-1)) {
        throw std::invalid_argument("Date and time are outside the supported range.");
    }
    return result;
}

bool allDigits(const std::string& value) {
    return std::all_of(value.begin(), value.end(), [](unsigned char ch) {
        return std::isdigit(ch) != 0;
    });
}

std::vector<std::string> parseCsvLine(const std::string& line) {
    std::vector<std::string> fields;
    std::string field;
    bool quoted = false;
    bool closedQuote = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char ch = line[i];
        if (quoted) {
            if (ch == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') {
                    field.push_back('"');
                    ++i;
                } else {
                    quoted = false;
                    closedQuote = true;
                }
            } else {
                field.push_back(ch);
            }
        } else if (ch == ',') {
            fields.push_back(field);
            field.clear();
            closedQuote = false;
        } else if (ch == '"' && field.empty() && !closedQuote) {
            quoted = true;
        } else if (closedQuote && ch != ' ' && ch != '\t') {
            throw std::invalid_argument("Unexpected character after a quoted CSV field.");
        } else {
            field.push_back(ch);
        }
    }
    if (quoted) {
        throw std::invalid_argument("Unterminated quoted CSV field.");
    }
    fields.push_back(field);
    return fields;
}

std::string csvField(const std::string& value) {
    if (value.find_first_of(",\"\r\n") == std::string::npos) {
        return value;
    }
    std::string escaped = "\"";
    for (char ch : value) {
        if (ch == '"') {
            escaped.push_back('"');
        }
        escaped.push_back(ch);
    }
    escaped.push_back('"');
    return escaped;
}

std::string csvRow(const std::vector<std::string>& fields) {
    std::ostringstream result;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        if (i != 0) result << ',';
        result << csvField(fields[i]);
    }
    return result.str();
}

std::vector<std::vector<std::string>> readCsv(
    const std::filesystem::path& path, const std::string& expectedHeader) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("Unable to open data file: " + path.string());
    }
    std::string line;
    if (!std::getline(input, line)) {
        throw std::runtime_error("Data file is empty: " + path.string());
    }
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line != expectedHeader) {
        throw std::runtime_error("Unexpected header in data file: " + path.string());
    }
    std::vector<std::vector<std::string>> records;
    std::size_t lineNumber = 1;
    while (std::getline(input, line)) {
        ++lineNumber;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        try {
            records.push_back(parseCsvLine(line));
        } catch (const std::exception& exception) {
            throw std::runtime_error(path.string() + ":" + std::to_string(lineNumber) +
                                     ": " + exception.what());
        }
    }
    if (input.bad()) {
        throw std::runtime_error("Unable to read data file: " + path.string());
    }
    return records;
}

long long parseInteger(const std::string& value, const std::string& field) {
    if (value.empty()) throw std::runtime_error("Empty numeric value for " + field + ".");
    std::size_t consumed = 0;
    long long parsed = 0;
    try {
        parsed = std::stoll(value, &consumed);
    } catch (const std::exception&) {
        throw std::runtime_error("Invalid numeric value for " + field + ".");
    }
    if (consumed != value.size()) {
        throw std::runtime_error("Invalid numeric value for " + field + ".");
    }
    return parsed;
}

void writeCsv(const std::filesystem::path& path,
              const std::vector<std::vector<std::string>>& rows) {
    std::filesystem::create_directories(path.parent_path());
    const std::filesystem::path temporary = path.string() + ".tmp";
    const std::filesystem::path backup = path.string() + ".bak";
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) throw std::runtime_error("Unable to write data file: " + temporary.string());
        for (const auto& row : rows) output << csvRow(row) << "\r\n";
        output.flush();
        if (!output) throw std::runtime_error("Failed while writing data file: " + temporary.string());
    }

    std::error_code error;
    const bool hadOriginal = std::filesystem::exists(path);
    if (hadOriginal) {
        std::filesystem::remove(backup, error);
        error.clear();
        std::filesystem::rename(path, backup, error);
        if (error) {
            std::filesystem::remove(temporary);
            throw std::runtime_error("Unable to preserve existing data file " +
                                     path.string() + ": " + error.message());
        }
    }
    std::filesystem::rename(temporary, path, error);
    if (error) {
        if (hadOriginal) {
            std::error_code restoreError;
            std::filesystem::rename(backup, path, restoreError);
        }
        std::filesystem::remove(temporary);
        throw std::runtime_error("Unable to replace data file " + path.string() +
                                 ": " + error.message());
    }
    if (hadOriginal) {
        std::filesystem::remove(backup, error);
    }
}

std::string compactTime(int minutes) {
    std::ostringstream result;
    result << std::setfill('0') << std::setw(2) << minutes / 60
           << std::setw(2) << minutes % 60;
    return result.str();
}

std::string directionCode(TripDirection direction) {
    return direction == TripDirection::ToCampus ? "TOC" : "TOH";
}

std::string joinStops(const std::vector<std::string>& stops) {
    std::ostringstream result;
    for (std::size_t i = 0; i < stops.size(); ++i) {
        if (i != 0) result << '|';
        result << stops[i];
    }
    return result.str();
}

std::vector<std::string> splitStops(const std::string& value) {
    std::vector<std::string> stops;
    std::istringstream input(value);
    std::string stop;
    while (std::getline(input, stop, '|')) {
        if (!stop.empty()) stops.push_back(stop);
    }
    return stops;
}

const std::string kRouteHeader = "route_id,college,duration_minutes,campus_stops";
const std::string kTripHeader = "trip_id,attendance_processed";
const std::string kStudentHeader = "student_id,name,no_show_strikes,lock_until";
const std::string kBookingHeader =
    "booking_id,student_id,trip_id,seat_number,booked_at,status,pickup,destination";
const std::string kSettingsHeader = "setting,value";

} // namespace

User::User(std::string id, std::string name)
    : id_(std::move(id)), name_(std::move(name)) {}

const std::string& User::id() const {
    return id_;
}

const std::string& User::name() const {
    return name_;
}

void User::setName(std::string name) {
    name_ = std::move(name);
}

Student::Student(std::string id, std::string name, int strikes, std::time_t lockUntil)
    : User(std::move(id), std::move(name)), strikes_(strikes), lockUntil_(lockUntil) {}

std::string Student::role() const {
    return "Student";
}

int Student::noShowStrikes() const {
    return strikes_;
}

std::time_t Student::lockUntil() const {
    return lockUntil_;
}

bool Student::isLocked(std::time_t now) const {
    return lockUntil_ > now;
}

bool Student::unlockIfExpired(std::time_t now) {
    if (lockUntil_ == 0 || now < lockUntil_) return false;
    strikes_ = 0;
    lockUntil_ = 0;
    return true;
}

void Student::recordNoShow(std::time_t now) {
    ++strikes_;
    if (strikes_ == 3) lockUntil_ = now + 7 * kDaySeconds;
}

void Student::restorePenalties(int strikes, std::time_t lockUntil) {
    if (strikes < 0 || strikes > 1000 || lockUntil < 0) {
        throw std::invalid_argument("Student penalty data is invalid.");
    }
    strikes_ = strikes;
    lockUntil_ = lockUntil;
}

const std::string& DriverAdmin::demonstrationPin() {
    static const std::string pin = "2468";
    return pin;
}

DriverAdmin::DriverAdmin() : User("ADMIN", "Driver administrator") {}

std::string DriverAdmin::role() const {
    return "Driver/Admin";
}

bool DriverAdmin::authenticate(const std::string& pin) const {
    return pin == demonstrationPin();
}

int BusTrip::availableSeats() const {
    return capacity - static_cast<int>(occupiedSeats.size());
}

SimulatedClock::SimulatedClock(std::time_t initialTime) : now_(initialTime) {}

std::time_t SimulatedClock::now() const {
    return now_;
}

void SimulatedClock::set(std::time_t value) {
    if (value < 0) throw std::invalid_argument("Clock date is invalid.");
    now_ = value;
}

void SimulatedClock::advance(std::int64_t seconds) {
    if ((seconds > 0 && now_ > std::numeric_limits<std::time_t>::max() - seconds) ||
        (seconds < 0 && now_ < std::numeric_limits<std::time_t>::min() - seconds)) {
        throw std::invalid_argument("Clock adjustment is outside the supported range.");
    }
    now_ += static_cast<std::time_t>(seconds);
}

std::time_t SimulatedClock::parse(const std::string& date, const std::string& time) {
    if (date.size() != 10 || date[4] != '-' || date[7] != '-' ||
        time.size() != 5 || time[2] != ':' ||
        !allDigits(date.substr(0, 4)) || !allDigits(date.substr(5, 2)) ||
        !allDigits(date.substr(8, 2)) || !allDigits(time.substr(0, 2)) ||
        !allDigits(time.substr(3, 2))) {
        throw std::invalid_argument("Enter a real date (YYYY-MM-DD) and time (HH:MM).");
    }
    const int year = std::stoi(date.substr(0, 4));
    const int month = std::stoi(date.substr(5, 2));
    const int day = std::stoi(date.substr(8, 2));
    const int hour = std::stoi(time.substr(0, 2));
    const int minute = std::stoi(time.substr(3, 2));
    if (year < 2000 || year > 2100 || month < 1 || month > 12 || day < 1 ||
        day > 31 || hour > 23 || minute > 59) {
        throw std::invalid_argument("Enter a valid calendar date and 24-hour time.");
    }
    std::tm local = {};
    local.tm_year = year - 1900;
    local.tm_mon = month - 1;
    local.tm_mday = day;
    local.tm_hour = hour;
    local.tm_min = minute;
    local.tm_isdst = 0;
    const std::time_t utcAsLocal = utcTime(local);
    const std::tm normalized = utcTm(utcAsLocal);
    if (normalized.tm_year != year - 1900 || normalized.tm_mon != month - 1 ||
        normalized.tm_mday != day || normalized.tm_hour != hour ||
        normalized.tm_min != minute) {
        throw std::invalid_argument("Enter a real calendar date and time.");
    }
    return utcAsLocal - kMalaysiaOffsetSeconds;
}

std::string SimulatedClock::date(std::time_t value) {
    const std::tm local = utcTm(value + kMalaysiaOffsetSeconds);
    char buffer[11] = {};
    if (std::strftime(buffer, sizeof(buffer), "%Y-%m-%d", &local) == 0) {
        throw std::runtime_error("Unable to format date.");
    }
    return buffer;
}

std::string SimulatedClock::time(std::time_t value) {
    const std::tm local = utcTm(value + kMalaysiaOffsetSeconds);
    char buffer[6] = {};
    if (std::strftime(buffer, sizeof(buffer), "%H:%M", &local) == 0) {
        throw std::runtime_error("Unable to format time.");
    }
    return buffer;
}

std::string SimulatedClock::dateTime(std::time_t value) {
    return date(value) + " " + time(value) + " MYT";
}

std::string SimulatedClock::duration(std::int64_t seconds) {
    const bool elapsed = seconds < 0;
    const std::uint64_t total = elapsed
        ? static_cast<std::uint64_t>(-(seconds + 1)) + 1
        : static_cast<std::uint64_t>(seconds);
    const std::uint64_t days = total / 86400;
    const std::uint64_t hours = (total % 86400) / 3600;
    const std::uint64_t minutes = (total % 3600) / 60;
    const std::uint64_t remainder = total % 60;
    std::ostringstream result;
    bool hasUnit = false;
    const auto append = [&](std::uint64_t value, const char* singular) {
        if (value == 0) return;
        if (hasUnit) result << ' ';
        result << value << ' ' << singular;
        if (value != 1) result << 's';
        hasUnit = true;
    };
    append(days, "day");
    append(hours, "hour");
    append(minutes, "minute");
    append(remainder, "second");
    if (!hasUnit) result << "0 seconds";
    if (elapsed) result << " ago";
    return result.str();
}

CSVStorage::CSVStorage(std::filesystem::path directory)
    : directory_(std::move(directory)) {
    std::filesystem::create_directories(directory_);
}

bool CSVStorage::empty() const {
    const std::vector<std::string> files = {
        "routes.csv", "trips.csv", "students.csv", "bookings.csv", "settings.csv"
    };
    const bool any = std::any_of(files.begin(), files.end(), [&](const std::string& file) {
        return std::filesystem::exists(directory_ / file);
    });
    if (!any) return true;
    for (const std::string& file : files) {
        if (!std::filesystem::exists(directory_ / file)) {
            throw std::runtime_error("Incomplete data directory; missing " + file +
                                     ". Preserve a backup before repairing it.");
        }
    }
    return false;
}

StoredData CSVStorage::load() const {
    StoredData data;
    data.simulatedTime = 0;
    data.nextBookingNumber = 1;

    for (const auto& row : readCsv(directory_ / "routes.csv", kRouteHeader)) {
        if (row.size() != 4) throw std::runtime_error("Malformed route record.");
        const long long duration = parseInteger(row[2], "route duration");
        if (duration < 10 || duration > 25) throw std::runtime_error("Route duration must be 10-25 minutes.");
        data.routes.push_back({row[0], row[1], static_cast<int>(duration), splitStops(row[3])});
    }
    for (const auto& row : readCsv(directory_ / "trips.csv", kTripHeader)) {
        if (row.size() != 2) throw std::runtime_error("Malformed trip record.");
        if (row[1] == "1") data.processedTrips.insert(row[0]);
        else if (row[1] != "0") throw std::runtime_error("Invalid trip attendance flag.");
    }
    for (const auto& row : readCsv(directory_ / "students.csv", kStudentHeader)) {
        if (row.size() != 4) throw std::runtime_error("Malformed student record.");
        const long long strikes = parseInteger(row[2], "student strikes");
        const long long lockUntil = parseInteger(row[3], "student lock expiry");
        if (strikes < 0 || strikes > 1000 || lockUntil < 0 || !BusBookingSystem::validStudentId(row[0])) {
            throw std::runtime_error("Invalid student record for " + row[0] + ".");
        }
        data.students.emplace_back(row[0], row[1], static_cast<int>(strikes),
                                   static_cast<std::time_t>(lockUntil));
    }
    for (const auto& row : readCsv(directory_ / "bookings.csv", kBookingHeader)) {
        if (row.size() != 8) throw std::runtime_error("Malformed booking record.");
        const long long seat = parseInteger(row[3], "booking seat");
        const long long bookedAt = parseInteger(row[4], "booking timestamp");
        BookingStatus status;
        if (row[5] == "confirmed") status = BookingStatus::Confirmed;
        else if (row[5] == "cancelled") status = BookingStatus::Cancelled;
        else if (row[5] == "boarded") status = BookingStatus::Boarded;
        else if (row[5] == "no_show") status = BookingStatus::NoShow;
        else throw std::runtime_error("Unknown booking status: " + row[5]);
        if (seat < 1 || seat > kSeatCapacity || bookedAt < 0 ||
            !BusBookingSystem::validStudentId(row[1])) {
            throw std::runtime_error("Invalid booking record " + row[0] + ".");
        }
        data.bookings.push_back({row[0], row[1], row[2], static_cast<int>(seat),
                                 static_cast<std::time_t>(bookedAt), status, row[6], row[7]});
    }
    for (const auto& row : readCsv(directory_ / "settings.csv", kSettingsHeader)) {
        if (row.size() != 2) throw std::runtime_error("Malformed settings record.");
        if (row[0] == "simulated_time") {
            data.simulatedTime = static_cast<std::time_t>(parseInteger(row[1], row[0]));
        } else if (row[0] == "next_booking_number") {
            const long long number = parseInteger(row[1], row[0]);
            if (number < 1) throw std::runtime_error("Invalid next booking number.");
            data.nextBookingNumber = static_cast<unsigned long>(number);
        } else {
            throw std::runtime_error("Unknown application setting: " + row[0]);
        }
    }
    if (data.routes.empty() || data.simulatedTime <= 0) {
        throw std::runtime_error("Persistent data is missing routes or simulated time.");
    }
    return data;
}

void CSVStorage::save(const StoredData& data) const {
    std::vector<std::vector<std::string>> routes{{"route_id", "college", "duration_minutes", "campus_stops"}};
    for (const Route& route : data.routes) {
        routes.push_back({route.id, route.college, std::to_string(route.durationMinutes),
                          joinStops(route.campusStops)});
    }
    writeCsv(directory_ / "routes.csv", routes);

    std::vector<std::vector<std::string>> trips{{"trip_id", "attendance_processed"}};
    for (const std::string& tripId : data.processedTrips) trips.push_back({tripId, "1"});
    writeCsv(directory_ / "trips.csv", trips);

    std::vector<std::vector<std::string>> students{{"student_id", "name", "no_show_strikes", "lock_until"}};
    for (const Student& student : data.students) {
        students.push_back({student.id(), student.name(), std::to_string(student.noShowStrikes()),
                            std::to_string(student.lockUntil())});
    }
    writeCsv(directory_ / "students.csv", students);

    std::vector<std::vector<std::string>> bookings{{
        "booking_id", "student_id", "trip_id", "seat_number", "booked_at", "status", "pickup", "destination"
    }};
    for (const Booking& booking : data.bookings) {
        bookings.push_back({booking.id, booking.studentId, booking.tripId,
            std::to_string(booking.seatNumber), std::to_string(booking.bookedAt),
            BusBookingSystem::statusName(booking.status), booking.pickup, booking.destination});
    }
    writeCsv(directory_ / "bookings.csv", bookings);

    writeCsv(directory_ / "settings.csv", {
        {"setting", "value"},
        {"simulated_time", std::to_string(data.simulatedTime)},
        {"next_booking_number", std::to_string(data.nextBookingNumber)}
    });
}

BusBookingSystem::BusBookingSystem(const std::filesystem::path& dataDirectory)
    : storage_(dataDirectory), clock_(), nextBookingNumber_(1) {
    loadOrSeed();
}

std::vector<std::string> BusBookingSystem::defaultCampusStops() {
    return {
        "FKMP", "G3", "Library (PTTA)", "Dewan Sultan Ibrahim (DSI)", "FPTP",
        "FPTV", "FKAAB", "FKEE", "Arked", "PKU", "CARE"
    };
}

void BusBookingSystem::loadOrSeed() {
    if (storage_.empty()) {
        seedDemoData();
        saveLocked();
        return;
    }
    StoredData data = storage_.load();
    routes_ = std::move(data.routes);
    students_ = std::move(data.students);
    bookings_ = std::move(data.bookings);
    processedTrips_ = std::move(data.processedTrips);
    clock_.set(data.simulatedTime);
    nextBookingNumber_ = data.nextBookingNumber;

    std::set<std::string> studentIds;
    for (const Student& student : students_) {
        if (!studentIds.insert(student.id()).second) {
            throw std::runtime_error("Duplicate student ID in persistent data: " + student.id());
        }
    }
    std::set<std::string> bookingIds;
    std::set<std::string> activeSeats;
    std::set<std::pair<std::string, std::string>> activeStudents;
    for (const Booking& booking : bookings_) {
        if (!bookingIds.insert(booking.id).second) {
            throw std::runtime_error("Duplicate booking ID in persistent data: " + booking.id);
        }
        if (!findStudentLocked(booking.studentId)) {
            throw std::runtime_error("Booking references missing student " + booking.studentId + ".");
        }
        if (booking.status == BookingStatus::Confirmed) {
            if (!activeSeats.insert(booking.tripId + "#" + std::to_string(booking.seatNumber)).second ||
                !activeStudents.insert({booking.tripId, booking.studentId}).second) {
                throw std::runtime_error("Conflicting active bookings found for trip " + booking.tripId + ".");
            }
        }
    }
}

void BusBookingSystem::seedDemoData() {
    routes_.clear();
    students_.clear();
    bookings_.clear();
    processedTrips_.clear();
    nextBookingNumber_ = 1;
    clock_.set(SimulatedClock::parse("2026-12-11", "07:30"));

    const std::vector<std::string> stops = defaultCampusStops();
    routes_ = {
        {"KKTF", "Kolej Kediaman Tun Fatimah (KKTF)", 15, stops},
        {"KKTDI", "Kolej Kediaman Tun Dr. Ismail (KKTDI)", 20, stops},
        {"PERWIRA", "Kolej Kediaman Perwira (KK Perwira)", 10, stops},
        {"TAMANU", "Kolej Kediaman Taman Universiti (KK Taman U)", 25, stops}
    };

    students_.emplace_back("AI230001", "Demo Student One");
    students_.emplace_back("AI230002", "Demo Student Two");
    students_.emplace_back("DE230010", "Third-Strike Demo Student", 2);
    students_.emplace_back("CD230025", "Locked Demo Student", 3,
        SimulatedClock::parse("2026-12-18", "07:30"));
    students_.emplace_back("DE230011", "Attendance Demo Student");

    const auto appendBooking = [&](const std::string& studentId, const std::string& tripId,
                                   int seat, const std::string& pickup,
                                   const std::string& destination) {
        std::ostringstream bookingId;
        bookingId << "BK" << std::setfill('0') << std::setw(6) << nextBookingNumber_++;
        bookings_.push_back({bookingId.str(), studentId, tripId, seat, clock_.now(),
                             BookingStatus::Confirmed, pickup, destination});
    };

    const std::string nearlyFullTrip = "2026-12-11-KKTF-TOC-0800";
    appendBooking("AI230002", nearlyFullTrip, 1, routes_[0].college, stops[0]);
    for (int i = 1; i <= 38; ++i) {
        std::ostringstream demoId;
        demoId << "DM" << std::setfill('0') << std::setw(6) << i;
        const std::string id = demoId.str();
        students_.emplace_back(id, "Demo Passenger " + std::to_string(i));
        const int seat = i + 1;
        appendBooking(id, nearlyFullTrip, seat, routes_[0].college, stops[0]);
    }

    const std::string attendanceTrip = "2026-12-11-KKTDI-TOC-0720";
    appendBooking("DE230010", attendanceTrip, 1, routes_[1].college, stops[1]);
    appendBooking("DE230011", attendanceTrip, 2, routes_[1].college, stops[2]);
}

void BusBookingSystem::saveLocked() const {
    storage_.save({routes_, students_, bookings_, processedTrips_, clock_.now(),
                   nextBookingNumber_});
}

Student* BusBookingSystem::findStudentLocked(const std::string& studentId) {
    const auto found = std::find_if(students_.begin(), students_.end(),
        [&](const Student& student) { return student.id() == studentId; });
    return found == students_.end() ? nullptr : &*found;
}

const Student* BusBookingSystem::findStudentLocked(const std::string& studentId) const {
    const auto found = std::find_if(students_.begin(), students_.end(),
        [&](const Student& student) { return student.id() == studentId; });
    return found == students_.end() ? nullptr : &*found;
}

std::string BusBookingSystem::normalizeStudentId(std::string value) {
    value = trim(value);
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::toupper(ch));
    });
    return value;
}

bool BusBookingSystem::validStudentId(const std::string& value) {
    return value.size() == 8 &&
        std::isalpha(static_cast<unsigned char>(value[0])) != 0 &&
        std::isalpha(static_cast<unsigned char>(value[1])) != 0 &&
        allDigits(value.substr(2));
}

std::string BusBookingSystem::normalizeName(const std::string& value) {
    const std::string result = trim(value);
    if (result.empty() || result.size() > 80 ||
        result.find_first_of("\r\n") != std::string::npos) {
        throw std::invalid_argument("Enter a name of 1-80 characters on a single line.");
    }
    return result;
}

std::string BusBookingSystem::statusName(BookingStatus status) {
    switch (status) {
    case BookingStatus::Confirmed: return "confirmed";
    case BookingStatus::Cancelled: return "cancelled";
    case BookingStatus::Boarded: return "boarded";
    case BookingStatus::NoShow: return "no_show";
    }
    throw std::logic_error("Unknown booking status.");
}

std::time_t BusBookingSystem::simulatedNow() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return clock_.now();
}

std::string BusBookingSystem::simulatedDateTime() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return SimulatedClock::dateTime(clock_.now());
}

void BusBookingSystem::advanceClock(std::int64_t seconds) {
    if (seconds == 0) throw std::invalid_argument("Clock advancement must be non-zero.");
    std::lock_guard<std::mutex> lock(mutex_);
    const std::time_t previous = clock_.now();
    clock_.advance(seconds);
    try {
        saveLocked();
    } catch (...) {
        clock_.set(previous);
        throw;
    }
}

void BusBookingSystem::setClock(const std::string& date, const std::string& time) {
    const std::time_t value = SimulatedClock::parse(date, time);
    std::lock_guard<std::mutex> lock(mutex_);
    const std::time_t previous = clock_.now();
    clock_.set(value);
    try {
        saveLocked();
    } catch (...) {
        clock_.set(previous);
        throw;
    }
}

std::vector<Route> BusBookingSystem::routes() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return routes_;
}

std::vector<std::string> BusBookingSystem::campusStops() const {
    return defaultCampusStops();
}

const Route& BusBookingSystem::routeLocked(const std::string& routeId) const {
    const auto found = std::find_if(routes_.begin(), routes_.end(),
        [&](const Route& route) { return route.id == routeId; });
    if (found == routes_.end()) throw std::invalid_argument("Unknown route: " + routeId);
    return *found;
}

std::vector<BusTrip> BusBookingSystem::tripsForDateLocked(const std::string& date) const {
    const std::time_t midnight = SimulatedClock::parse(date, "00:00");
    std::vector<BusTrip> trips;
    for (const Route& route : routes_) {
        for (TripDirection direction : {TripDirection::ToCampus, TripDirection::ToCollege}) {
            for (int minute = kFirstServiceMinute; minute <= kLastServiceMinute;
                 minute += kServiceFrequencyMinutes) {
                const std::string departureText = compactTime(minute);
                std::tm departureLocal = utcTm(midnight + kMalaysiaOffsetSeconds);
                departureLocal.tm_hour = minute / 60;
                departureLocal.tm_min = minute % 60;
                departureLocal.tm_sec = 0;
                const std::time_t departure = utcTime(departureLocal) - kMalaysiaOffsetSeconds;
                const std::time_t arrival = departure +
                    static_cast<std::time_t>(route.durationMinutes) * 60;
                const int slot = (minute - kFirstServiceMinute) / kServiceFrequencyMinutes;
                const char* busSuffix = slot % 2 == 0 ? "A" : "B";
                const std::string busId = route.id + "-" + directionCode(direction) + "-" + busSuffix;
                const std::string origin = direction == TripDirection::ToCampus
                    ? route.college : "Main Campus";
                const std::string destination = direction == TripDirection::ToCampus
                    ? "Main Campus" : route.college;
                const std::string tripId = date + "-" + route.id + "-" +
                    directionCode(direction) + "-" + departureText;
                BusTrip trip{tripId, route.id, busId, origin, destination, direction,
                    departure, arrival, kSeatCapacity, {}, processedTrips_.count(tripId) != 0};
                refreshTripOccupancyLocked(trip);
                trips.push_back(std::move(trip));
            }
        }
    }
    return trips;
}

void BusBookingSystem::refreshTripOccupancyLocked(BusTrip& trip) const {
    trip.occupiedSeats.clear();
    for (const Booking& booking : bookings_) {
        if (booking.tripId == trip.id && booking.status == BookingStatus::Confirmed) {
            trip.occupiedSeats.insert(booking.seatNumber);
        }
    }
}

std::vector<BusTrip> BusBookingSystem::tripsForDate(const std::string& date) const {
    SimulatedClock::parse(date, "00:00");
    std::lock_guard<std::mutex> lock(mutex_);
    return tripsForDateLocked(date);
}

BusTrip BusBookingSystem::tripLocked(const std::string& tripId) const {
    if (tripId.size() < 10 || tripId[4] != '-' || tripId[7] != '-') {
        throw std::invalid_argument("Trip ID is invalid.");
    }
    const std::string date = tripId.substr(0, 10);
    const std::vector<BusTrip> trips = tripsForDateLocked(date);
    const auto found = std::find_if(trips.begin(), trips.end(),
        [&](const BusTrip& item) { return item.id == tripId; });
    if (found == trips.end()) throw std::invalid_argument("Trip was not found on that date.");
    return *found;
}

BusTrip BusBookingSystem::trip(const std::string& tripId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return tripLocked(tripId);
}

BusTrip BusBookingSystem::nextAvailableTrip(const std::string& tripId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const BusTrip selected = tripLocked(tripId);
    const std::string date = tripId.substr(0, 10);
    const std::vector<BusTrip> candidates = tripsForDateLocked(date);
    const auto found = std::find_if(candidates.begin(), candidates.end(),
        [&](const BusTrip& candidate) {
            return candidate.routeId == selected.routeId &&
                   candidate.direction == selected.direction &&
                   candidate.departure > selected.departure &&
                   candidate.availableSeats() > 0;
        });
    if (found == candidates.end()) {
        throw std::invalid_argument("No later departure has available seats on this route today.");
    }
    return *found;
}

std::vector<int> BusBookingSystem::availableSeats(const std::string& tripId) const {
    const BusTrip selected = trip(tripId);
    std::vector<int> result;
    for (int seat = 1; seat <= selected.capacity; ++seat) {
        if (selected.occupiedSeats.count(seat) == 0) result.push_back(seat);
    }
    return result;
}

Student BusBookingSystem::registerStudent(const std::string& studentId, const std::string& name) {
    const std::string id = normalizeStudentId(studentId);
    if (!validStudentId(id)) throw std::invalid_argument("Student ID must be two letters followed by six digits.");
    const std::string cleanName = normalizeName(name);
    std::lock_guard<std::mutex> lock(mutex_);
    Student* existing = findStudentLocked(id);
    if (existing) return *existing;
    students_.emplace_back(id, cleanName);
    try {
        saveLocked();
    } catch (...) {
        students_.pop_back();
        throw;
    }
    return students_.back();
}

Student BusBookingSystem::studentStatus(const std::string& studentId) {
    const std::string id = normalizeStudentId(studentId);
    if (!validStudentId(id)) throw std::invalid_argument("Student ID must be two letters followed by six digits.");
    std::lock_guard<std::mutex> lock(mutex_);
    Student* found = findStudentLocked(id);
    if (!found) throw std::invalid_argument("Student account was not found.");
    const Student previous = *found;
    if (found->unlockIfExpired(clock_.now())) {
        try {
            saveLocked();
        } catch (...) {
            *found = previous;
            throw;
        }
    }
    return *found;
}

std::vector<Student> BusBookingSystem::students() {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::vector<Student> previous = students_;
    bool changed = false;
    for (Student& student : students_) changed = student.unlockIfExpired(clock_.now()) || changed;
    if (changed) {
        try {
            saveLocked();
        } catch (...) {
            students_ = previous;
            throw;
        }
    }
    return students_;
}

std::vector<Booking> BusBookingSystem::bookingsForStudent(const std::string& studentId) const {
    const std::string id = normalizeStudentId(studentId);
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Booking> result;
    for (const Booking& booking : bookings_) {
        if (booking.studentId == id) result.push_back(booking);
    }
    return result;
}

std::vector<Booking> BusBookingSystem::bookingsForTrip(const std::string& tripId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Booking> result;
    for (const Booking& booking : bookings_) {
        if (booking.tripId == tripId) result.push_back(booking);
    }
    return result;
}

std::vector<Booking> BusBookingSystem::bookings() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return bookings_;
}

Booking BusBookingSystem::bookSeat(const std::string& studentId, const std::string& name,
                                   const std::string& tripId, const std::string& pickup,
                                   const std::string& destination, int seatNumber) {
    const std::string id = normalizeStudentId(studentId);
    if (!validStudentId(id)) throw std::invalid_argument("Student ID must be two letters followed by six digits.");
    const std::string cleanName = normalizeName(name);
    const std::string cleanPickup = trim(pickup);
    const std::string cleanDestination = trim(destination);

    std::lock_guard<std::mutex> lock(mutex_);
    BusTrip selected = tripLocked(tripId);
    const Route& route = routeLocked(selected.routeId);
    if (selected.departure <= clock_.now()) {
        throw std::invalid_argument("This trip has already departed; choose a later departure.");
    }
    if (seatNumber < 1 || seatNumber > selected.capacity) {
        throw std::invalid_argument("Seat number must be between 1 and 40.");
    }
    if (selected.direction == TripDirection::ToCampus) {
        if (cleanPickup != route.college ||
            std::find(route.campusStops.begin(), route.campusStops.end(), cleanDestination) ==
                route.campusStops.end()) {
            throw std::invalid_argument("Choose this route's college as pickup and a listed campus stop as destination.");
        }
    } else if (cleanDestination != route.college ||
               std::find(route.campusStops.begin(), route.campusStops.end(), cleanPickup) ==
                   route.campusStops.end()) {
        throw std::invalid_argument("Choose a listed campus stop as pickup and this route's college as destination.");
    }

    const auto occupied = selected.occupiedSeats.find(seatNumber);
    if (occupied != selected.occupiedSeats.end()) throw std::invalid_argument("That seat is already occupied.");
    if (selected.availableSeats() == 0) throw std::invalid_argument("This bus is full; choose another departure.");
    for (const Booking& booking : bookings_) {
        if (booking.tripId == tripId && booking.studentId == id &&
            booking.status == BookingStatus::Confirmed) {
            throw std::invalid_argument("This student already has an active booking on that trip.");
        }
    }

    std::vector<Student> oldStudents = students_;
    const std::size_t oldBookingCount = bookings_.size();
    const unsigned long oldNextNumber = nextBookingNumber_;
    Student* student = findStudentLocked(id);
    if (!student) {
        students_.emplace_back(id, cleanName);
        student = &students_.back();
    }
    student->unlockIfExpired(clock_.now());
    if (student->isLocked(clock_.now())) {
        const std::time_t expiry = student->lockUntil();
        students_ = std::move(oldStudents);
        throw std::invalid_argument("Account is locked until " +
                                    SimulatedClock::dateTime(expiry) + ".");
    }

    std::ostringstream bookingId;
    bookingId << "BK" << std::setfill('0') << std::setw(6) << nextBookingNumber_++;
    Booking created{bookingId.str(), id, tripId, seatNumber, clock_.now(),
                    BookingStatus::Confirmed, cleanPickup, cleanDestination};
    bookings_.push_back(created);
    try {
        saveLocked();
    } catch (...) {
        students_ = std::move(oldStudents);
        bookings_.resize(oldBookingCount);
        nextBookingNumber_ = oldNextNumber;
        throw;
    }
    return created;
}

Booking BusBookingSystem::cancelBooking(const std::string& studentId,
                                        const std::string& bookingId) {
    const std::string id = normalizeStudentId(studentId);
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = std::find_if(bookings_.begin(), bookings_.end(),
        [&](const Booking& booking) {
            return booking.id == bookingId && booking.studentId == id &&
                   booking.status == BookingStatus::Confirmed;
        });
    if (found == bookings_.end()) throw std::invalid_argument("Active booking was not found for this student.");
    const BusTrip selected = tripLocked(found->tripId);
    const std::time_t remaining = selected.departure - clock_.now();
    if (remaining < kCancellationWindowSeconds) {
        if (remaining < 0) {
            throw std::invalid_argument("Cancellation rejected: the bus departed " +
                SimulatedClock::duration(-remaining) +
                ". Cancellation requires at least 60 minutes before departure.");
        }
        throw std::invalid_argument("Cancellation rejected: " +
            SimulatedClock::duration(remaining) +
            " remain. Cancellation requires at least 60 minutes before departure.");
    }
    const Booking previous = *found;
    found->status = BookingStatus::Cancelled;
    try {
        saveLocked();
    } catch (...) {
        *found = previous;
        throw;
    }
    return *found;
}

std::vector<AttendanceResult> BusBookingSystem::processAttendance(
    const std::string& tripId, const std::vector<std::string>& boardedStudentIds) {
    std::lock_guard<std::mutex> lock(mutex_);
    BusTrip selected = tripLocked(tripId);
    if (selected.departure > clock_.now()) {
        throw std::invalid_argument("Attendance may only be processed after the trip departs.");
    }
    if (processedTrips_.count(tripId) != 0) {
        throw std::invalid_argument("Attendance has already been processed for this trip.");
    }

    std::set<std::string> boarded;
    for (const std::string& rawId : boardedStudentIds) {
        const std::string id = normalizeStudentId(rawId);
        if (!validStudentId(id)) throw std::invalid_argument("Malformed Student ID in boarded list.");
        boarded.insert(id);
    }
    std::set<std::string> confirmedIds;
    for (const Booking& booking : bookings_) {
        if (booking.tripId == tripId && booking.status == BookingStatus::Confirmed) {
            confirmedIds.insert(booking.studentId);
        }
    }
    for (const std::string& id : boarded) {
        if (confirmedIds.count(id) == 0) {
            throw std::invalid_argument("Student " + id + " has no confirmed booking on this trip.");
        }
    }

    const std::vector<Booking> oldBookings = bookings_;
    const std::vector<Student> oldStudents = students_;
    const std::set<std::string> oldProcessed = processedTrips_;
    std::vector<AttendanceResult> result;
    for (Booking& booking : bookings_) {
        if (booking.tripId != tripId || booking.status != BookingStatus::Confirmed) continue;
        const bool present = boarded.count(booking.studentId) != 0;
        booking.status = present ? BookingStatus::Boarded : BookingStatus::NoShow;
        Student* student = findStudentLocked(booking.studentId);
        if (student == nullptr) {
            bookings_ = oldBookings;
            students_ = oldStudents;
            throw std::runtime_error("Booking has no corresponding student record.");
        }
        if (!present) student->recordNoShow(clock_.now());
        result.push_back({booking.studentId, booking.status, student->noShowStrikes(),
                          student->lockUntil()});
    }
    processedTrips_.insert(tripId);
    try {
        saveLocked();
    } catch (...) {
        bookings_ = oldBookings;
        students_ = oldStudents;
        processedTrips_ = oldProcessed;
        throw;
    }
    return result;
}

void BusBookingSystem::resetDemoData() {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::vector<Route> oldRoutes = routes_;
    const std::vector<Student> oldStudents = students_;
    const std::vector<Booking> oldBookings = bookings_;
    const std::set<std::string> oldProcessed = processedTrips_;
    const std::time_t oldTime = clock_.now();
    const unsigned long oldNextNumber = nextBookingNumber_;
    seedDemoData();
    try {
        saveLocked();
    } catch (...) {
        routes_ = oldRoutes;
        students_ = oldStudents;
        bookings_ = oldBookings;
        processedTrips_ = oldProcessed;
        clock_.set(oldTime);
        nextBookingNumber_ = oldNextNumber;
        throw;
    }
}
