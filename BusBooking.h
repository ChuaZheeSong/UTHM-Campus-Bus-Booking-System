#ifndef BUS_BOOKING_H
#define BUS_BOOKING_H

#include <ctime>
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

class User {
public:
    User(std::string id, std::string name);
    virtual ~User() = default;

    const std::string& id() const;
    const std::string& name() const;
    virtual std::string role() const = 0;

protected:
    void setName(std::string name);

private:
    std::string id_;
    std::string name_;
};

class Student final : public User {
public:
    Student(std::string id, std::string name, int strikes = 0,
            std::time_t lockUntil = 0);

    std::string role() const override;
    int noShowStrikes() const;
    std::time_t lockUntil() const;
    bool isLocked(std::time_t now) const;
    bool unlockIfExpired(std::time_t now);
    void recordNoShow(std::time_t now);
    void restorePenalties(int strikes, std::time_t lockUntil);

private:
    int strikes_;
    std::time_t lockUntil_;
};

class DriverAdmin final : public User {
public:
    DriverAdmin();
    std::string role() const override;
};

struct Route {
    std::string id;
    std::string college;
    int durationMinutes;
    std::vector<std::string> campusStops;
};

enum class TripDirection {
    ToCampus,
    ToCollege
};

struct BusTrip {
    std::string id;
    std::string routeId;
    std::string busId;
    std::string origin;
    std::string destination;
    TripDirection direction;
    std::time_t departure;
    std::time_t arrival;
    int capacity;
    std::set<int> occupiedSeats;
    bool attendanceProcessed;

    int availableSeats() const;
};

enum class BookingStatus {
    Confirmed,
    Cancelled,
    Boarded,
    NoShow
};

struct Booking {
    std::string id;
    std::string studentId;
    std::string tripId;
    int seatNumber;
    std::time_t bookedAt;
    BookingStatus status;
    std::string pickup;
    std::string destination;
};

class SimulatedClock {
public:
    explicit SimulatedClock(std::time_t initialTime = 0);

    std::time_t now() const;
    void set(std::time_t value);
    void advance(std::int64_t seconds);
    static std::time_t parse(const std::string& date, const std::string& time);
    static std::string date(std::time_t value);
    static std::string time(std::time_t value);
    static std::string dateTime(std::time_t value);
    static std::string duration(std::int64_t seconds);

private:
    std::time_t now_;
};

struct AttendanceResult {
    std::string studentId;
    BookingStatus status;
    int strikes;
    std::time_t lockUntil;
};

struct StoredData {
    std::vector<Route> routes;
    std::vector<Student> students;
    std::vector<Booking> bookings;
    std::set<std::string> processedTrips;
    std::time_t simulatedTime;
    unsigned long nextBookingNumber;
};

class CSVStorage {
public:
    explicit CSVStorage(std::filesystem::path directory);
    bool empty() const;
    StoredData load() const;
    void save(const StoredData& data) const;

private:
    std::filesystem::path directory_;
};

class SQLiteStorage {
public:
    explicit SQLiteStorage(std::filesystem::path location);
    bool empty() const;
    StoredData load() const;
    void save(const StoredData& data) const;

private:
    std::filesystem::path databaseFile_;
};

class BusBookingSystem {
public:
    explicit BusBookingSystem(const std::filesystem::path& dataDirectory = "data");
    BusBookingSystem(const BusBookingSystem&) = delete;
    BusBookingSystem& operator=(const BusBookingSystem&) = delete;

    std::time_t simulatedNow() const;
    std::string simulatedDateTime() const;
    void advanceClock(std::int64_t seconds);
    void setClock(const std::string& date, const std::string& time);

    std::vector<Route> routes() const;
    std::vector<std::string> campusStops() const;
    std::vector<BusTrip> tripsForDate(const std::string& date) const;
    BusTrip trip(const std::string& tripId) const;
    BusTrip nextAvailableTrip(const std::string& tripId) const;
    std::vector<int> availableSeats(const std::string& tripId) const;

    Student registerStudent(const std::string& studentId, const std::string& name);
    Student studentStatus(const std::string& studentId);
    std::vector<Student> students();
    std::vector<Booking> bookingsForStudent(const std::string& studentId) const;
    std::vector<Booking> bookingsForTrip(const std::string& tripId) const;
    std::vector<Booking> bookings() const;

    Booking bookSeat(const std::string& studentId, const std::string& name,
                     const std::string& tripId, const std::string& pickup,
                     const std::string& destination, int seatNumber);
    Booking cancelBooking(const std::string& studentId, const std::string& bookingId);
    std::vector<AttendanceResult> processAttendance(
        const std::string& tripId, const std::vector<std::string>& boardedStudentIds);
    void resetDemoData();

    static std::string normalizeStudentId(std::string value);
    static bool validStudentId(const std::string& value);
    static std::string statusName(BookingStatus status);
    static std::vector<std::string> defaultCampusStops();

private:
    mutable std::mutex mutex_;
    SQLiteStorage storage_;
    std::vector<Route> routes_;
    std::vector<Student> students_;
    std::vector<Booking> bookings_;
    std::set<std::string> processedTrips_;
    SimulatedClock clock_;
    unsigned long nextBookingNumber_;

    void loadOrSeed();
    void saveLocked() const;
    void seedDemoData();
    Student* findStudentLocked(const std::string& studentId);
    const Student* findStudentLocked(const std::string& studentId) const;
    std::vector<BusTrip> tripsForDateLocked(const std::string& date) const;
    BusTrip tripLocked(const std::string& tripId) const;
    void refreshTripOccupancyLocked(BusTrip& trip) const;
    const Route& routeLocked(const std::string& routeId) const;
    static std::string normalizeName(const std::string& value);
};

#endif
