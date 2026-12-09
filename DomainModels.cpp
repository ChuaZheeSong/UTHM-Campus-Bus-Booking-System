#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#include "BusBooking.h"

#include <algorithm>
#include <cctype>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace {

constexpr std::time_t kMalaysiaOffsetSeconds = 8 * 60 * 60;
constexpr std::time_t kDaySeconds = 24 * 60 * 60;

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

std::string trimValue(const std::string& value) {
    const auto first = std::find_if_not(value.begin(), value.end(),
        [](unsigned char ch) { return std::isspace(ch) != 0; });
    const auto last = std::find_if_not(value.rbegin(), value.rend(),
        [](unsigned char ch) { return std::isspace(ch) != 0; }).base();
    return first < last ? std::string(first, last) : std::string();
}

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

DriverAdmin::DriverAdmin() : User("ADMIN", "Driver administrator") {}

std::string DriverAdmin::role() const {
    return "Driver/Admin";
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

std::vector<std::string> BusBookingSystem::defaultCampusStops() {
    return {"Masjid Haji Muhammad Yassin"};
}

std::string BusBookingSystem::normalizeStudentId(std::string value) {
    value = trimValue(value);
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

std::string BusBookingSystem::statusName(BookingStatus status) {
    switch (status) {
    case BookingStatus::Confirmed: return "confirmed";
    case BookingStatus::Cancelled: return "cancelled";
    case BookingStatus::Boarded: return "boarded";
    case BookingStatus::NoShow: return "no_show";
    }
    throw std::logic_error("Unknown booking status.");
}
