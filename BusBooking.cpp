#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#include "BusBooking.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <sqlite3.h>

namespace {

constexpr std::time_t kMalaysiaOffsetSeconds = 8 * 60 * 60;
constexpr std::time_t kCancellationWindowSeconds = 60 * 60;
constexpr int kSeatCapacity = 40;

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

struct ScheduleRow {
    std::string busId;
    std::vector<std::string> departureTimes;
};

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

void checkSQLite(sqlite3* db, int result, const std::string& operation) {
    if (result != SQLITE_OK) {
        throw std::runtime_error(operation + ": " + sqlite3_errmsg(db));
    }
}

class SQLiteConnection {
public:
    explicit SQLiteConnection(const std::filesystem::path& path) {
        const int result = sqlite3_open_v2(path.string().c_str(), &db_,
            SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr);
        if (result != SQLITE_OK) {
            const std::string message = db_ == nullptr
                ? "Unable to open SQLite database."
                : sqlite3_errmsg(db_);
            if (db_ != nullptr) sqlite3_close(db_);
            db_ = nullptr;
            throw std::runtime_error("Unable to open SQLite database: " + message);
        }
        sqlite3_busy_timeout(db_, 5000);
        execute("PRAGMA foreign_keys = ON");
        execute("PRAGMA journal_mode = WAL");
        execute(
            "CREATE TABLE IF NOT EXISTS routes ("
            "route_id TEXT PRIMARY KEY, college TEXT NOT NULL, duration_minutes INTEGER NOT NULL "
            "CHECK(duration_minutes BETWEEN 10 AND 25));"
            "CREATE TABLE IF NOT EXISTS route_stops ("
            "route_id TEXT NOT NULL REFERENCES routes(route_id) ON DELETE CASCADE,"
            "position INTEGER NOT NULL, stop_name TEXT NOT NULL,"
            "PRIMARY KEY(route_id, position), UNIQUE(route_id, stop_name));"
            "CREATE TABLE IF NOT EXISTS students ("
            "student_id TEXT PRIMARY KEY, name TEXT NOT NULL, no_show_strikes INTEGER NOT NULL "
            "CHECK(no_show_strikes >= 0), lock_until INTEGER NOT NULL DEFAULT 0);"
            "CREATE TABLE IF NOT EXISTS trips ("
            "trip_id TEXT PRIMARY KEY, attendance_processed INTEGER NOT NULL DEFAULT 0 "
            "CHECK(attendance_processed IN (0, 1)));"
            "CREATE TABLE IF NOT EXISTS bookings ("
            "booking_id TEXT PRIMARY KEY, student_id TEXT NOT NULL REFERENCES students(student_id),"
            "trip_id TEXT NOT NULL, seat_number INTEGER NOT NULL CHECK(seat_number BETWEEN 1 AND 40),"
            "booked_at INTEGER NOT NULL, status TEXT NOT NULL CHECK(status IN "
            "('confirmed', 'cancelled', 'boarded', 'no_show')),"
            "pickup TEXT NOT NULL, destination TEXT NOT NULL);"
            "CREATE UNIQUE INDEX IF NOT EXISTS active_booking_seat "
            "ON bookings(trip_id, seat_number) WHERE status = 'confirmed';"
            "CREATE UNIQUE INDEX IF NOT EXISTS active_booking_student "
            "ON bookings(trip_id, student_id) WHERE status = 'confirmed';"
            "CREATE TABLE IF NOT EXISTS attendance_records ("
            "trip_id TEXT NOT NULL, student_id TEXT NOT NULL REFERENCES students(student_id),"
            "result TEXT NOT NULL CHECK(result IN ('boarded', 'no_show')),"
            "PRIMARY KEY(trip_id, student_id));"
            "CREATE TABLE IF NOT EXISTS system_settings (key TEXT PRIMARY KEY, value TEXT NOT NULL);");
    }

    ~SQLiteConnection() {
        if (db_ != nullptr) sqlite3_close(db_);
    }

    SQLiteConnection(const SQLiteConnection&) = delete;
    SQLiteConnection& operator=(const SQLiteConnection&) = delete;

    sqlite3* get() const {
        return db_;
    }

    void execute(const std::string& sql) const {
        char* errorMessage = nullptr;
        const int result = sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &errorMessage);
        if (result != SQLITE_OK) {
            const std::string message = errorMessage == nullptr
                ? sqlite3_errmsg(db_) : errorMessage;
            sqlite3_free(errorMessage);
            throw std::runtime_error("SQLite operation failed: " + message);
        }
    }

private:
    sqlite3* db_ = nullptr;
};

class SQLiteStatement {
public:
    SQLiteStatement(sqlite3* db, const char* sql) : db_(db) {
        checkSQLite(db_, sqlite3_prepare_v2(db_, sql, -1, &statement_, nullptr),
                    "Unable to prepare SQLite statement");
    }

    ~SQLiteStatement() {
        sqlite3_finalize(statement_);
    }

    SQLiteStatement(const SQLiteStatement&) = delete;
    SQLiteStatement& operator=(const SQLiteStatement&) = delete;

    sqlite3_stmt* get() const {
        return statement_;
    }

    void bind(int index, const std::string& value) {
        checkSQLite(db_, sqlite3_bind_text(statement_, index, value.c_str(), -1, SQLITE_TRANSIENT),
                    "Unable to bind SQLite text value");
    }

    void bind(int index, long long value) {
        checkSQLite(db_, sqlite3_bind_int64(statement_, index, value),
                    "Unable to bind SQLite integer value");
    }

    void insert() {
        const int result = sqlite3_step(statement_);
        if (result != SQLITE_DONE) {
            throw std::runtime_error("SQLite insert failed: " + std::string(sqlite3_errmsg(db_)));
        }
        checkSQLite(db_, sqlite3_reset(statement_), "Unable to reset SQLite statement");
        checkSQLite(db_, sqlite3_clear_bindings(statement_), "Unable to clear SQLite bindings");
    }

private:
    sqlite3* db_;
    sqlite3_stmt* statement_ = nullptr;
};

std::string sqliteText(sqlite3_stmt* statement, int column) {
    const unsigned char* value = sqlite3_column_text(statement, column);
    return value == nullptr ? std::string() : reinterpret_cast<const char*>(value);
}

BookingStatus parseBookingStatus(const std::string& value) {
    if (value == "confirmed") return BookingStatus::Confirmed;
    if (value == "cancelled") return BookingStatus::Cancelled;
    if (value == "boarded") return BookingStatus::Boarded;
    if (value == "no_show") return BookingStatus::NoShow;
    throw std::runtime_error("Unknown booking status in SQLite data: " + value);
}

} // namespace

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

SQLiteStorage::SQLiteStorage(std::filesystem::path location) {
    if (location.extension() == ".sqlite3" || location.extension() == ".db") {
        databaseFile_ = std::move(location);
    } else {
        databaseFile_ = std::move(location) / "uthm_bus.sqlite3";
    }
    if (!databaseFile_.parent_path().empty()) {
        std::filesystem::create_directories(databaseFile_.parent_path());
    }
}

bool SQLiteStorage::empty() const {
    SQLiteConnection connection(databaseFile_);
    SQLiteStatement statement(connection.get(),
        "SELECT (SELECT COUNT(*) FROM routes), (SELECT COUNT(*) FROM students), "
        "(SELECT COUNT(*) FROM bookings), (SELECT COUNT(*) FROM system_settings)");
    const int result = sqlite3_step(statement.get());
    if (result != SQLITE_ROW) {
        throw std::runtime_error("Unable to inspect SQLite routes: " +
                                 std::string(sqlite3_errmsg(connection.get())));
    }
    const bool noRoutes = sqlite3_column_int64(statement.get(), 0) == 0;
    const bool hasOtherData = sqlite3_column_int64(statement.get(), 1) != 0 ||
        sqlite3_column_int64(statement.get(), 2) != 0 ||
        sqlite3_column_int64(statement.get(), 3) != 0;
    if (noRoutes && hasOtherData) {
        throw std::runtime_error("SQLite database is incomplete; refusing to overwrite its records.");
    }
    return noRoutes;
}

StoredData SQLiteStorage::load() const {
    SQLiteConnection connection(databaseFile_);
    sqlite3* db = connection.get();
    StoredData data;
    data.simulatedTime = 0;
    data.nextBookingNumber = 1;
    std::map<std::string, std::vector<std::string>> routeStops;

    {
        SQLiteStatement statement(db, "SELECT route_id, college, duration_minutes FROM routes");
        while (true) {
            const int result = sqlite3_step(statement.get());
            if (result == SQLITE_DONE) break;
            if (result != SQLITE_ROW) {
                throw std::runtime_error("Unable to load SQLite routes: " +
                                         std::string(sqlite3_errmsg(db)));
            }
            const std::string routeId = sqliteText(statement.get(), 0);
            data.routes.push_back({routeId, sqliteText(statement.get(), 1),
                sqlite3_column_int(statement.get(), 2), {}});
            routeStops.emplace(routeId, std::vector<std::string>{});
        }
    }
    {
        SQLiteStatement statement(db,
            "SELECT route_id, stop_name FROM route_stops ORDER BY route_id, position");
        while (true) {
            const int result = sqlite3_step(statement.get());
            if (result == SQLITE_DONE) break;
            if (result != SQLITE_ROW) {
                throw std::runtime_error("Unable to load SQLite route stops: " +
                                         std::string(sqlite3_errmsg(db)));
            }
            routeStops[sqliteText(statement.get(), 0)].push_back(sqliteText(statement.get(), 1));
        }
    }
    for (Route& route : data.routes) {
        route.campusStops = std::move(routeStops[route.id]);
    }
    {
        SQLiteStatement statement(db,
            "SELECT student_id, name, no_show_strikes, lock_until FROM students");
        while (true) {
            const int result = sqlite3_step(statement.get());
            if (result == SQLITE_DONE) break;
            if (result != SQLITE_ROW) {
                throw std::runtime_error("Unable to load SQLite students: " +
                                         std::string(sqlite3_errmsg(db)));
            }
            data.students.emplace_back(sqliteText(statement.get(), 0), sqliteText(statement.get(), 1),
                sqlite3_column_int(statement.get(), 2),
                static_cast<std::time_t>(sqlite3_column_int64(statement.get(), 3)));
        }
    }
    {
        SQLiteStatement statement(db,
            "SELECT booking_id, student_id, trip_id, seat_number, booked_at, status, pickup, destination "
            "FROM bookings ORDER BY booking_id");
        while (true) {
            const int result = sqlite3_step(statement.get());
            if (result == SQLITE_DONE) break;
            if (result != SQLITE_ROW) {
                throw std::runtime_error("Unable to load SQLite bookings: " +
                                         std::string(sqlite3_errmsg(db)));
            }
            data.bookings.push_back({
                sqliteText(statement.get(), 0), sqliteText(statement.get(), 1),
                sqliteText(statement.get(), 2), sqlite3_column_int(statement.get(), 3),
                static_cast<std::time_t>(sqlite3_column_int64(statement.get(), 4)),
                parseBookingStatus(sqliteText(statement.get(), 5)),
                sqliteText(statement.get(), 6), sqliteText(statement.get(), 7)
            });
        }
    }
    {
        SQLiteStatement statement(db, "SELECT trip_id FROM trips WHERE attendance_processed = 1");
        while (true) {
            const int result = sqlite3_step(statement.get());
            if (result == SQLITE_DONE) break;
            if (result != SQLITE_ROW) {
                throw std::runtime_error("Unable to load SQLite trip attendance: " +
                                         std::string(sqlite3_errmsg(db)));
            }
            data.processedTrips.insert(sqliteText(statement.get(), 0));
        }
    }
    {
        SQLiteStatement statement(db, "SELECT key, value FROM system_settings");
        while (true) {
            const int result = sqlite3_step(statement.get());
            if (result == SQLITE_DONE) break;
            if (result != SQLITE_ROW) {
                throw std::runtime_error("Unable to load SQLite settings: " +
                                         std::string(sqlite3_errmsg(db)));
            }
            const std::string key = sqliteText(statement.get(), 0);
            const std::string value = sqliteText(statement.get(), 1);
            if (key == "simulated_time") {
                data.simulatedTime = static_cast<std::time_t>(parseInteger(value, key));
            } else if (key == "next_booking_number") {
                const long long number = parseInteger(value, key);
                if (number < 1) throw std::runtime_error("Invalid next booking number in SQLite.");
                data.nextBookingNumber = static_cast<unsigned long>(number);
            } else {
                throw std::runtime_error("Unknown SQLite setting: " + key);
            }
        }
    }
    if (data.routes.empty() || data.simulatedTime <= 0) {
        throw std::runtime_error("SQLite data is missing routes or simulated time.");
    }
    return data;
}

void SQLiteStorage::save(const StoredData& data) const {
    SQLiteConnection connection(databaseFile_);
    sqlite3* db = connection.get();
    connection.execute("BEGIN IMMEDIATE");
    try {
        connection.execute(
            "DELETE FROM attendance_records; DELETE FROM bookings; DELETE FROM trips;"
            "DELETE FROM students; DELETE FROM route_stops; DELETE FROM routes;"
            "DELETE FROM system_settings;");

        SQLiteStatement insertRoute(db,
            "INSERT INTO routes(route_id, college, duration_minutes) VALUES(?, ?, ?)");
        SQLiteStatement insertStop(db,
            "INSERT INTO route_stops(route_id, position, stop_name) VALUES(?, ?, ?)");
        for (const Route& route : data.routes) {
            insertRoute.bind(1, route.id);
            insertRoute.bind(2, route.college);
            insertRoute.bind(3, route.durationMinutes);
            insertRoute.insert();
            for (std::size_t index = 0; index < route.campusStops.size(); ++index) {
                insertStop.bind(1, route.id);
                insertStop.bind(2, static_cast<long long>(index));
                insertStop.bind(3, route.campusStops[index]);
                insertStop.insert();
            }
        }

        SQLiteStatement insertStudent(db,
            "INSERT INTO students(student_id, name, no_show_strikes, lock_until) VALUES(?, ?, ?, ?)");
        for (const Student& student : data.students) {
            insertStudent.bind(1, student.id());
            insertStudent.bind(2, student.name());
            insertStudent.bind(3, student.noShowStrikes());
            insertStudent.bind(4, static_cast<long long>(student.lockUntil()));
            insertStudent.insert();
        }

        std::set<std::string> tripIds = data.processedTrips;
        for (const Booking& booking : data.bookings) tripIds.insert(booking.tripId);
        SQLiteStatement insertTrip(db,
            "INSERT INTO trips(trip_id, attendance_processed) VALUES(?, ?)");
        for (const std::string& tripId : tripIds) {
            insertTrip.bind(1, tripId);
            insertTrip.bind(2, data.processedTrips.count(tripId) == 0 ? 0 : 1);
            insertTrip.insert();
        }

        SQLiteStatement insertBooking(db,
            "INSERT INTO bookings(booking_id, student_id, trip_id, seat_number, booked_at, status, "
            "pickup, destination) VALUES(?, ?, ?, ?, ?, ?, ?, ?)");
        SQLiteStatement insertAttendance(db,
            "INSERT INTO attendance_records(trip_id, student_id, result) VALUES(?, ?, ?)");
        for (const Booking& booking : data.bookings) {
            insertBooking.bind(1, booking.id);
            insertBooking.bind(2, booking.studentId);
            insertBooking.bind(3, booking.tripId);
            insertBooking.bind(4, booking.seatNumber);
            insertBooking.bind(5, static_cast<long long>(booking.bookedAt));
            insertBooking.bind(6, BusBookingSystem::statusName(booking.status));
            insertBooking.bind(7, booking.pickup);
            insertBooking.bind(8, booking.destination);
            insertBooking.insert();
            if (booking.status == BookingStatus::Boarded ||
                booking.status == BookingStatus::NoShow) {
                insertAttendance.bind(1, booking.tripId);
                insertAttendance.bind(2, booking.studentId);
                insertAttendance.bind(3, BusBookingSystem::statusName(booking.status));
                insertAttendance.insert();
            }
        }

        SQLiteStatement insertSetting(db,
            "INSERT INTO system_settings(key, value) VALUES(?, ?)");
        insertSetting.bind(1, "simulated_time");
        insertSetting.bind(2, std::to_string(data.simulatedTime));
        insertSetting.insert();
        insertSetting.bind(1, "next_booking_number");
        insertSetting.bind(2, std::to_string(data.nextBookingNumber));
        insertSetting.insert();
        connection.execute("COMMIT");
    } catch (...) {
        sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

BusBookingSystem::BusBookingSystem(const std::filesystem::path& dataDirectory)
    : storage_(dataDirectory), clock_(), nextBookingNumber_(1) {
    loadOrSeed();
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
    routes_ = {{"PAGOH", "Kolej Kediaman Pagoh", 25, stops}};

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

    const std::string nearlyFullTrip = "2026-12-11-BAS1-0745";
    appendBooking("AI230002", nearlyFullTrip, 1, routes_[0].college, stops[0]);
    for (int i = 1; i <= 38; ++i) {
        std::ostringstream demoId;
        demoId << "DM" << std::setfill('0') << std::setw(6) << i;
        const std::string id = demoId.str();
        students_.emplace_back(id, "Demo Passenger " + std::to_string(i));
        const int seat = i + 1;
        appendBooking(id, nearlyFullTrip, seat, routes_[0].college, stops[0]);
    }

    const std::string attendanceTrip = "2026-12-11-BAS2-0830";
    appendBooking("DE230010", attendanceTrip, 1, routes_[0].college, stops[0]);
    appendBooking("DE230011", attendanceTrip, 2, routes_[0].college, stops[0]);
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

std::string BusBookingSystem::normalizeName(const std::string& value) {
    const std::string result = trim(value);
    if (result.empty() || result.size() > 80 ||
        result.find_first_of("\r\n") != std::string::npos) {
        throw std::invalid_argument("Enter a name of 1-80 characters on a single line.");
    }
    return result;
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
    const std::time_t localNoon = SimulatedClock::parse(date, "12:00");
    const int weekday = utcTm(localNoon + kMalaysiaOffsetSeconds).tm_wday;
    static const std::vector<ScheduleRow> mondayToThursday = {
        {"BAS 1", {"07:30", "07:45", "08:00", "09:30", "10:15", "11:30",
                   "13:15", "13:45", "15:45", "17:15"}},
        {"BAS 2", {"07:30", "07:45", "08:15", "09:45", "10:30", "11:45",
                   "13:30", "14:00", "16:00", "17:45"}},
        {"BAS 3", {"07:30", "07:45", "08:30", "09:45", "10:45", "12:00",
                   "13:30", "14:15", "16:00", "18:00"}},
        {"BAS 4", {"07:30", "07:45", "08:45", "10:00", "11:00", "12:30",
                   "13:30", "14:45", "16:15", "18:30"}},
        {"BAS 5", {"07:30", "07:45", "09:15", "10:00", "11:15", "12:45",
                   "13:45", "15:15", "17:00", "19:00"}},
        {"BAS 6", {"15:30", "16:30", "17:30", "18:30", "19:30", "19:45",
                   "20:15", "21:15", "22:30", "23:00"}}
    };
    static const std::vector<ScheduleRow> friday = {
        {"BAS 1", {"07:30", "07:45", "08:15", "10:15", "12:15", "14:30",
                   "15:15", "16:30", "18:15"}},
        {"BAS 2", {"07:30", "07:45", "08:30", "10:30", "12:15", "14:30",
                   "15:45", "16:30", "18:45"}},
        {"BAS 3", {"07:30", "07:45", "08:45", "10:45", "12:15", "14:30",
                   "16:30", "17:30", "19:00"}},
        {"BAS 4", {"07:30", "07:45", "09:15", "11:15", "12:15", "14:30",
                   "16:30", "17:30", "19:00"}},
        {"BAS 5", {"07:30", "07:45", "09:30", "11:30", "12:15", "14:30",
                   "16:30", "17:30", "19:00"}},
        {"BAS 6", {"07:30", "07:45", "09:45", "11:45", "12:15", "14:30",
                   "16:30", "17:30", "19:00"}}
    };
    const std::vector<ScheduleRow>* rows = nullptr;
    if (weekday >= 1 && weekday <= 4) rows = &mondayToThursday;
    else if (weekday == 5) rows = &friday;
    if (rows == nullptr) return {};

    const Route& route = routes_.front();
    std::vector<BusTrip> trips;
    const auto appendTrip = [&](const std::string& busId, const std::string& time,
                                bool prayerService, TripDirection direction) {
        const std::time_t departure = SimulatedClock::parse(date, time);
        const std::time_t arrival = departure +
            static_cast<std::time_t>(route.durationMinutes) * 60;
        std::string id = date + "-" + busId.substr(0, 3) + busId.substr(4, 1);
        id += "-" + compactTime(
            (std::stoi(time.substr(0, 2)) * 60) + std::stoi(time.substr(3, 2)));
        if (prayerService) id += "-SOLAT";
        if (direction == TripDirection::ToCollege) id += "-RETURN";
        const std::string origin = direction == TripDirection::ToCampus
            ? route.college : route.campusStops.front();
        const std::string destination = direction == TripDirection::ToCampus
            ? route.campusStops.front() : route.college;
        BusTrip trip{id, route.id, busId, origin, destination, direction,
            departure, arrival, kSeatCapacity, {}, processedTrips_.count(id) != 0};
        refreshTripOccupancyLocked(trip);
        trips.push_back(std::move(trip));
    };

    for (const ScheduleRow& row : *rows) {
        for (const std::string& time : row.departureTimes) {
            appendTrip(row.busId, time, false, TripDirection::ToCampus);
            appendTrip(row.busId, time, false, TripDirection::ToCollege);
        }
    }
    if (weekday == 5) {
        for (int bus = 1; bus <= 6; ++bus) {
            const std::string busId = "BAS " + std::to_string(bus) + " - Solat Jumaat";
            appendTrip(busId, "12:30", true, TripDirection::ToCampus);
            appendTrip(busId, "12:30", true, TripDirection::ToCollege);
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
