#include <httplib.h>
#include <nlohmann/json.hpp>
#include <sqlite3.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using json = nlohmann::json;

const int kSeatCapacity = 40;
const std::string kPickup = "Kolej Kediaman Pagoh";
const std::string kDropOff = "Masjid Haji Muhammad Yassin";

class Database {
public:
    explicit Database(const std::string& path) : handle_(nullptr) {
        if (sqlite3_open(path.c_str(), &handle_) != SQLITE_OK) {
            std::string error = handle_ ? sqlite3_errmsg(handle_) : "open failed";
            if (handle_) sqlite3_close(handle_);
            throw std::runtime_error("Unable to open database: " + error);
        }
        sqlite3_busy_timeout(handle_, 5000);
        execute("PRAGMA journal_mode=WAL");
        execute("PRAGMA foreign_keys=ON");
        execute(
            "CREATE TABLE IF NOT EXISTS students ("
            "student_id TEXT PRIMARY KEY, name TEXT NOT NULL, "
            "strikes INTEGER NOT NULL DEFAULT 0, lock_until INTEGER NOT NULL DEFAULT 0)");
        execute(
            "CREATE TABLE IF NOT EXISTS bookings ("
            "booking_id TEXT PRIMARY KEY, student_id TEXT NOT NULL REFERENCES students(student_id), "
            "trip_id TEXT NOT NULL, bus TEXT NOT NULL, departure INTEGER NOT NULL, "
            "seat_number INTEGER NOT NULL, status TEXT NOT NULL DEFAULT 'booked')");
        execute(
            "CREATE UNIQUE INDEX IF NOT EXISTS one_active_booking_per_seat "
            "ON bookings(trip_id, seat_number) WHERE status = 'booked'");
        execute(
            "CREATE UNIQUE INDEX IF NOT EXISTS one_booking_per_student_trip "
            "ON bookings(trip_id, student_id) WHERE status = 'booked'");
        execute(
            "CREATE INDEX IF NOT EXISTS bookings_by_student "
            "ON bookings(student_id, departure)");
    }

    ~Database() {
        if (handle_) sqlite3_close(handle_);
    }

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    sqlite3* handle() const { return handle_; }

    void execute(const std::string& sql) {
        char* error = nullptr;
        if (sqlite3_exec(handle_, sql.c_str(), nullptr, nullptr, &error) != SQLITE_OK) {
            std::string message = error ? error : sqlite3_errmsg(handle_);
            sqlite3_free(error);
            throw std::runtime_error(message);
        }
    }

private:
    sqlite3* handle_;
};

class Statement {
public:
    Statement(sqlite3* db, const std::string& sql) : statement_(nullptr) {
        if (sqlite3_prepare_v2(db, sql.c_str(), -1, &statement_, nullptr) != SQLITE_OK) {
            throw std::runtime_error(sqlite3_errmsg(db));
        }
    }

    ~Statement() { sqlite3_finalize(statement_); }

    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    void bind(int index, const std::string& value) {
        if (sqlite3_bind_text(statement_, index, value.c_str(), -1, SQLITE_TRANSIENT) != SQLITE_OK) {
            throw std::runtime_error(sqlite3_errmsg(sqlite3_db_handle(statement_)));
        }
    }

    void bind(int index, sqlite3_int64 value) {
        if (sqlite3_bind_int64(statement_, index, value) != SQLITE_OK) {
            throw std::runtime_error(sqlite3_errmsg(sqlite3_db_handle(statement_)));
        }
    }

    int step() { return sqlite3_step(statement_); }
    std::string text(int column) const {
        const unsigned char* value = sqlite3_column_text(statement_, column);
        return value ? reinterpret_cast<const char*>(value) : "";
    }
    sqlite3_int64 integer(int column) const {
        return sqlite3_column_int64(statement_, column);
    }

private:
    sqlite3_stmt* statement_;
};

struct BusTrip {
    std::string id;
    std::string bus;
    std::string date;
    std::string time;
    std::time_t departure;
};

struct ScheduleRow {
    const char* bus;
    std::vector<std::string> times;
};

std::string environment(const char* name, const std::string& fallback) {
    const char* value = std::getenv(name);
    return value && *value ? value : fallback;
}

std::string upper(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
    return value;
}

bool validStudentId(const std::string& value) {
    if (value.size() < 4 || value.size() > 32) return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char ch) {
        return std::isalnum(ch) || ch == '-' || ch == '_';
    });
}

std::time_t asUtc(std::tm value) {
#ifdef _WIN32
    return _mkgmtime(&value);
#else
    return timegm(&value);
#endif
}

std::tm utcTm(std::time_t timestamp) {
    std::tm value = {};
#ifdef _WIN32
    if (gmtime_s(&value, &timestamp) != 0) {
        throw std::runtime_error("Unable to convert timestamp to UTC.");
    }
#else
    if (!gmtime_r(&timestamp, &value)) {
        throw std::runtime_error("Unable to convert timestamp to UTC.");
    }
#endif
    return value;
}

bool parseDate(const std::string& input, std::tm& parsed) {
    if (input.size() != 10 || input[4] != '-' || input[7] != '-') return false;
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (i == 4 || i == 7) continue;
        if (!std::isdigit(static_cast<unsigned char>(input[i]))) return false;
    }
    int year = 0, month = 0, day = 0;
    if (std::sscanf(input.c_str(), "%4d-%2d-%2d", &year, &month, &day) != 3) return false;
    parsed = {};
    parsed.tm_year = year - 1900;
    parsed.tm_mon = month - 1;
    parsed.tm_mday = day;
    parsed.tm_hour = 12;
    parsed.tm_isdst = -1;
    std::time_t timestamp = asUtc(parsed);
    if (timestamp == static_cast<std::time_t>(-1)) return false;
    std::tm normalized = utcTm(timestamp);
    return normalized.tm_year == year - 1900 &&
           normalized.tm_mon == month - 1 &&
           normalized.tm_mday == day;
}

std::string dateString(const std::tm& value) {
    char buffer[11];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%d", &value);
    return buffer;
}

std::string todayDate() {
    std::time_t malaysiaNow = std::time(nullptr) + 8 * 60 * 60;
    return dateString(utcTm(malaysiaNow));
}

std::string malaysiaDateTime(std::time_t timestamp) {
    std::time_t malaysiaTime = timestamp + 8 * 60 * 60;
    std::tm value = utcTm(malaysiaTime);
    char buffer[17];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M", &value);
    return std::string(buffer) + " MYT";
}

std::string malaysiaTime(std::time_t timestamp) {
    std::time_t malaysiaTime = timestamp + 8 * 60 * 60;
    std::tm value = utcTm(malaysiaTime);
    char buffer[6];
    std::strftime(buffer, sizeof(buffer), "%H:%M", &value);
    return buffer;
}

std::vector<BusTrip> tripsForDate(const std::string& date) {
    std::tm parsed = {};
    if (!parseDate(date, parsed)) throw std::invalid_argument("Date must be a real date in YYYY-MM-DD format.");

    static const std::vector<ScheduleRow> mondayToThursday = {
        {"BAS 1", {"07:30","07:45","08:00","09:30","10:15","11:30","13:15","13:45","15:45","17:15"}},
        {"BAS 2", {"07:30","07:45","08:15","09:45","10:30","11:45","13:30","14:00","16:00","17:45"}},
        {"BAS 3", {"07:30","07:45","08:30","09:45","10:45","12:00","13:30","14:15","16:00","18:00"}},
        {"BAS 4", {"07:30","07:45","08:45","10:00","11:00","12:30","13:30","14:45","16:15","18:30"}},
        {"BAS 5", {"07:30","07:45","09:15","10:00","11:15","12:45","13:45","15:15","17:00","19:00"}},
        {"BAS 6", {"15:30","16:30","17:30","18:30","19:30","19:45","20:15","21:15","22:30","23:00"}}
    };
    static const std::vector<ScheduleRow> friday = {
        {"BAS 1", {"07:30","07:45","08:15","10:15","12:15","14:30","15:15","16:30","18:15"}},
        {"BAS 2", {"07:30","07:45","08:30","10:30","12:15","14:30","15:45","16:30","18:45"}},
        {"BAS 3", {"07:30","07:45","08:45","10:45","12:15","14:30","16:30","17:30","19:00"}},
        {"BAS 4", {"07:30","07:45","09:15","11:15","12:15","14:30","16:30","17:30","19:00"}},
        {"BAS 5", {"07:30","07:45","09:30","11:30","12:15","14:30","16:30","17:30","19:00"}},
        {"BAS 6", {"07:30","07:45","09:45","11:45","12:15","14:30","16:30","17:30","19:00"}}
    };

    std::time_t noon = asUtc(parsed);
    int weekday = utcTm(noon).tm_wday;
    const std::vector<ScheduleRow>* rows = nullptr;
    if (weekday >= 1 && weekday <= 4) rows = &mondayToThursday;
    else if (weekday == 5) rows = &friday;
    if (!rows) return {};

    std::vector<BusTrip> trips;
    for (const ScheduleRow& row : *rows) {
        for (const std::string& time : row.times) {
            int hour = std::atoi(time.substr(0, 2).c_str());
            int minute = std::atoi(time.substr(3, 2).c_str());
            std::tm departure = parsed;
            departure.tm_hour = hour;
            departure.tm_min = minute;
            departure.tm_sec = 0;
            departure.tm_isdst = -1;
            std::time_t departureAt = asUtc(departure) - 8 * 60 * 60;

            std::string busCode = row.bus;
            busCode.erase(std::remove(busCode.begin(), busCode.end(), ' '), busCode.end());
            std::string compactTime = time;
            compactTime.erase(std::remove(compactTime.begin(), compactTime.end(), ':'), compactTime.end());
            std::ostringstream id;
            id << date << '-' << busCode << '-' << compactTime;
            trips.push_back({id.str(), row.bus, date, time, departureAt});
        }
    }
    if (weekday == 5) {
        std::tm departure = parsed;
        departure.tm_hour = 12;
        departure.tm_min = 30;
        departure.tm_sec = 0;
        std::time_t departureAt = asUtc(departure) - 8 * 60 * 60;
        for (int bus = 1; bus <= 6; ++bus) {
            std::string busName = "BAS " + std::to_string(bus) + " - Solat Jumaat";
            std::ostringstream id;
            id << date << "-BAS" << bus << "-1230-SOLAT";
            trips.push_back({id.str(), busName, date, "12:30", departureAt});
        }
    }
    return trips;
}

std::string dateFromTripId(const std::string& tripId) {
    return tripId.size() >= 10 ? tripId.substr(0, 10) : "";
}

json tripJson(sqlite3* db, const BusTrip& trip) {
    Statement count(db, "SELECT COUNT(*) FROM bookings WHERE trip_id = ? AND status = 'booked'");
    count.bind(1, trip.id);
    if (count.step() != SQLITE_ROW) throw std::runtime_error(sqlite3_errmsg(db));
    int occupied = static_cast<int>(count.integer(0));
    return {
        {"id", trip.id},
        {"bus", trip.bus},
        {"date", trip.date},
        {"departureTime", trip.time},
        {"departureAt", static_cast<sqlite3_int64>(trip.departure)},
        {"arrivalTime", malaysiaTime(trip.departure + 25 * 60)},
        {"pickup", kPickup},
        {"dropOff", kDropOff},
        {"capacity", kSeatCapacity},
        {"occupied", occupied},
        {"available", kSeatCapacity - occupied}
    };
}

json bookingJson(const Statement& row) {
    return {
        {"id", row.text(0)},
        {"studentId", row.text(1)},
        {"studentName", row.text(2)},
        {"tripId", row.text(3)},
        {"bus", row.text(4)},
        {"departureAt", row.integer(5)},
        {"seatNumber", row.integer(6)},
        {"status", row.text(7)}
    };
}

void error(httplib::Response& response, int status, const std::string& message) {
    response.status = status;
    response.set_content(json{{"error", message}}.dump(), "application/json");
}

json requestJson(const httplib::Request& request) {
    json body = json::parse(request.body, nullptr, false);
    if (body.is_discarded() || !body.is_object()) {
        throw std::invalid_argument("Request body must be a valid JSON object.");
    }
    return body;
}

std::string stringField(const json& body, const std::string& field) {
    if (!body.contains(field) || !body[field].is_string()) {
        throw std::invalid_argument(field + " must be text.");
    }
    return body[field].get<std::string>();
}

void handleFailure(httplib::Response& response, const std::exception& exception) {
    std::cerr << "Request failed: " << exception.what() << '\n';
    error(response, 500, "The server could not complete the request.");
}

} // namespace

int main() {
    const std::string databasePath = environment("BUS_DB_PATH", "bus_booking.sqlite3");
    const std::string allowedOrigin = environment("FRONTEND_ORIGIN", "http://localhost:8000");
    const std::string adminToken = environment("ADMIN_TOKEN", "");

    try {
        Database initialize(databasePath);
    } catch (const std::exception& exception) {
        std::cerr << "Database initialization failed: " << exception.what() << '\n';
        return 1;
    }

    httplib::Server server;
    server.set_payload_max_length(64 * 1024);
    server.set_pre_routing_handler([&](const httplib::Request& request, httplib::Response& response) {
        std::string origin = request.get_header_value("Origin");
        if (!origin.empty() && (allowedOrigin == "*" || origin == allowedOrigin)) {
            response.set_header("Access-Control-Allow-Origin", origin);
            response.set_header("Vary", "Origin");
            response.set_header("Access-Control-Allow-Methods", "GET, POST, DELETE, OPTIONS");
            response.set_header("Access-Control-Allow-Headers", "Content-Type, X-Admin-Token");
        }
        if (request.method == "OPTIONS") {
            response.status = 204;
            return httplib::Server::HandlerResponse::Handled;
        }
        return httplib::Server::HandlerResponse::Unhandled;
    });

    server.Get("/api/health", [](const httplib::Request&, httplib::Response& response) {
        response.set_content(json{{"status", "ok"}, {"service", "UTHM Bus API"}}.dump(),
                             "application/json");
    });

    server.Get("/api/trips", [databasePath](const httplib::Request& request, httplib::Response& response) {
        try {
            std::string date = request.has_param("date")
                ? request.get_param_value("date")
                : todayDate();
            std::vector<BusTrip> trips = tripsForDate(date);
            Database db(databasePath);
            json result = json::array();
            for (const BusTrip& trip : trips) result.push_back(tripJson(db.handle(), trip));
            response.set_content(json{{"date", date}, {"trips", result}}.dump(), "application/json");
        } catch (const std::invalid_argument& exception) {
            error(response, 400, exception.what());
        } catch (const std::exception& exception) {
            handleFailure(response, exception);
        }
    });

    server.Post("/api/bookings", [databasePath](const httplib::Request& request, httplib::Response& response) {
        try {
            json body = requestJson(request);
            std::string studentId = upper(stringField(body, "studentId"));
            std::string name = stringField(body, "name");
            std::string tripId = stringField(body, "tripId");
            if (!validStudentId(studentId) || name.empty() || name.size() > 80 || tripId.empty()) {
                error(response, 400, "Provide a valid student ID, name (up to 80 characters), and trip.");
                return;
            }

            std::vector<BusTrip> trips = tripsForDate(dateFromTripId(tripId));
            auto selected = std::find_if(trips.begin(), trips.end(),
                [&](const BusTrip& trip) { return trip.id == tripId; });
            if (selected == trips.end()) {
                error(response, 404, "Trip was not found on the selected timetable.");
                return;
            }
            if (selected->departure <= std::time(nullptr)) {
                error(response, 409, "Bookings are closed for this departure.");
                return;
            }

            Database db(databasePath);
            db.execute("BEGIN IMMEDIATE");
            try {
                Statement addStudent(db.handle(),
                    "INSERT INTO students(student_id, name) VALUES(?, ?) "
                    "ON CONFLICT(student_id) DO UPDATE SET name = excluded.name");
                addStudent.bind(1, studentId);
                addStudent.bind(2, name);
                if (addStudent.step() != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db.handle()));

                Statement lock(db.handle(), "SELECT strikes, lock_until FROM students WHERE student_id = ?");
                lock.bind(1, studentId);
                if (lock.step() != SQLITE_ROW) throw std::runtime_error("Student record was not found.");
                sqlite3_int64 lockUntil = lock.integer(1);
                if (lockUntil > std::time(nullptr)) {
                    db.execute("ROLLBACK");
                    error(response, 403, "This account is locked until " +
                          malaysiaDateTime(static_cast<std::time_t>(lockUntil)) + ".");
                    return;
                }

                Statement alreadyBooked(db.handle(),
                    "SELECT 1 FROM bookings WHERE trip_id = ? AND student_id = ? AND status = 'booked'");
                alreadyBooked.bind(1, tripId);
                alreadyBooked.bind(2, studentId);
                if (alreadyBooked.step() == SQLITE_ROW) {
                    db.execute("ROLLBACK");
                    error(response, 409, "This student already has a seat on this trip.");
                    return;
                }

                std::set<int> occupied;
                Statement seats(db.handle(),
                    "SELECT seat_number FROM bookings WHERE trip_id = ? AND status = 'booked'");
                seats.bind(1, tripId);
                while (seats.step() == SQLITE_ROW) occupied.insert(static_cast<int>(seats.integer(0)));
                int seat = 1;
                while (seat <= kSeatCapacity && occupied.count(seat)) ++seat;
                if (seat > kSeatCapacity) {
                    db.execute("ROLLBACK");
                    error(response, 409, "This bus is full.");
                    return;
                }

                std::ostringstream bookingId;
                Statement insert(db.handle(),
                    "INSERT INTO bookings(booking_id, student_id, trip_id, bus, departure, seat_number) "
                    "VALUES(lower(hex(randomblob(16))), ?, ?, ?, ?, ?)");
                insert.bind(1, studentId);
                insert.bind(2, tripId);
                insert.bind(3, selected->bus);
                insert.bind(4, static_cast<sqlite3_int64>(selected->departure));
                insert.bind(5, seat);
                if (insert.step() != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db.handle()));
                Statement getBookingId(db.handle(),
                    "SELECT booking_id FROM bookings WHERE trip_id = ? AND student_id = ? AND status = 'booked'");
                getBookingId.bind(1, tripId);
                getBookingId.bind(2, studentId);
                if (getBookingId.step() != SQLITE_ROW) throw std::runtime_error(sqlite3_errmsg(db.handle()));
                bookingId << getBookingId.text(0);
                db.execute("COMMIT");
                response.status = 201;
                response.set_content(json{{"bookingId", bookingId.str()}, {"tripId", tripId},
                    {"studentId", studentId}, {"seatNumber", seat}, {"status", "booked"}}.dump(),
                    "application/json");
            } catch (...) {
                db.execute("ROLLBACK");
                throw;
            }
        } catch (const std::invalid_argument& exception) {
            error(response, 400, exception.what());
        } catch (const std::exception& exception) {
            handleFailure(response, exception);
        }
    });

    server.Get("/api/bookings", [databasePath](const httplib::Request& request, httplib::Response& response) {
        std::string studentId = upper(request.get_param_value("studentId"));
        if (!validStudentId(studentId)) {
            error(response, 400, "Provide a valid studentId query parameter.");
            return;
        }
        try {
            Database db(databasePath);
            Statement bookings(db.handle(),
                "SELECT b.booking_id, b.student_id, s.name, b.trip_id, b.bus, "
                "b.departure, b.seat_number, b.status FROM bookings b "
                "JOIN students s ON s.student_id = b.student_id "
                "WHERE b.student_id = ? ORDER BY b.departure DESC");
            bookings.bind(1, studentId);
            json result = json::array();
            while (bookings.step() == SQLITE_ROW) result.push_back(bookingJson(bookings));

            Statement student(db.handle(),
                "SELECT strikes, lock_until FROM students WHERE student_id = ?");
            student.bind(1, studentId);
            int strikes = 0;
            sqlite3_int64 lockUntil = 0;
            if (student.step() == SQLITE_ROW) {
                strikes = static_cast<int>(student.integer(0));
                lockUntil = student.integer(1);
            }
            response.set_content(json{{"studentId", studentId}, {"strikes", strikes},
                {"lockUntil", lockUntil}, {"bookings", result}}.dump(), "application/json");
        } catch (const std::exception& exception) {
            handleFailure(response, exception);
        }
    });

    server.Delete(R"(/api/bookings/(.+))",
        [databasePath](const httplib::Request& request, httplib::Response& response) {
        std::string bookingId = request.matches[1];
        std::string studentId = upper(request.get_param_value("studentId"));
        if (!validStudentId(studentId)) {
            error(response, 400, "Provide the booking owner's studentId.");
            return;
        }
        try {
            Database db(databasePath);
            Statement find(db.handle(),
                "SELECT departure, seat_number FROM bookings "
                "WHERE booking_id = ? AND student_id = ? AND status = 'booked'");
            find.bind(1, bookingId);
            find.bind(2, studentId);
            if (find.step() != SQLITE_ROW) {
                error(response, 404, "Active booking not found.");
                return;
            }
            if (find.integer(0) - std::time(nullptr) <= 60 * 60) {
                error(response, 409, "Cancellation is only allowed more than one hour before departure.");
                return;
            }
            Statement cancel(db.handle(),
                "UPDATE bookings SET status = 'cancelled' WHERE booking_id = ?");
            cancel.bind(1, bookingId);
            if (cancel.step() != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db.handle()));
            response.set_content(json{{"status", "cancelled"},
                {"seatNumber", find.integer(1)}}.dump(), "application/json");
        } catch (const std::exception& exception) {
            handleFailure(response, exception);
        }
    });

    server.Post("/api/admin/no-shows",
        [databasePath, adminToken](const httplib::Request& request, httplib::Response& response) {
        if (adminToken.empty()) {
            error(response, 503, "Admin actions are disabled until ADMIN_TOKEN is configured.");
            return;
        }
        if (request.get_header_value("X-Admin-Token") != adminToken) {
            error(response, 401, "Invalid admin token.");
            return;
        }
        try {
            json body = requestJson(request);
            std::string tripId = stringField(body, "tripId");
            if (!body.contains("boardedStudentIds") || !body["boardedStudentIds"].is_array()) {
                error(response, 400, "boardedStudentIds must be an array.");
                return;
            }
            std::vector<BusTrip> trips = tripsForDate(dateFromTripId(tripId));
            auto selected = std::find_if(trips.begin(), trips.end(),
                [&](const BusTrip& trip) { return trip.id == tripId; });
            if (selected == trips.end()) {
                error(response, 404, "Trip was not found on the selected timetable.");
                return;
            }
            if (selected->departure > std::time(nullptr)) {
                error(response, 409, "No-show processing is only allowed after departure.");
                return;
            }
            std::set<std::string> boardedIds;
            for (const json& value : body["boardedStudentIds"]) {
                if (!value.is_string()) {
                    error(response, 400, "Every boarded student ID must be text.");
                    return;
                }
                boardedIds.insert(upper(value.get<std::string>()));
            }

            Database db(databasePath);
            db.execute("BEGIN IMMEDIATE");
            json outcomes = json::array();
            try {
                Statement booked(db.handle(),
                    "SELECT student_id FROM bookings WHERE trip_id = ? AND status = 'booked'");
                booked.bind(1, tripId);
                std::vector<std::string> bookedIds;
                while (booked.step() == SQLITE_ROW) bookedIds.push_back(booked.text(0));

                for (const std::string& studentId : bookedIds) {
                    bool boarded = boardedIds.count(studentId) > 0;
                    Statement updateBooking(db.handle(),
                        "UPDATE bookings SET status = ? WHERE trip_id = ? AND student_id = ? AND status = 'booked'");
                    updateBooking.bind(1, boarded ? "boarded" : "no_show");
                    updateBooking.bind(2, tripId);
                    updateBooking.bind(3, studentId);
                    if (updateBooking.step() != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db.handle()));
                    if (boarded) {
                        outcomes.push_back({{"studentId", studentId}, {"status", "boarded"}});
                        continue;
                    }

                    Statement strike(db.handle(),
                        "UPDATE students SET strikes = strikes + 1 WHERE student_id = ?");
                    strike.bind(1, studentId);
                    if (strike.step() != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db.handle()));
                    Statement penalty(db.handle(),
                        "UPDATE students SET lock_until = MAX(lock_until, ?) "
                        "WHERE student_id = ? AND strikes >= 3");
                    penalty.bind(1, static_cast<sqlite3_int64>(std::time(nullptr) + 7 * 24 * 60 * 60));
                    penalty.bind(2, studentId);
                    if (penalty.step() != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db.handle()));
                    Statement result(db.handle(),
                        "SELECT strikes, lock_until FROM students WHERE student_id = ?");
                    result.bind(1, studentId);
                    if (result.step() != SQLITE_ROW) throw std::runtime_error("Student record was not found.");
                    outcomes.push_back({{"studentId", studentId}, {"status", "no_show"},
                        {"strikes", result.integer(0)}, {"lockUntil", result.integer(1)}});
                }
                db.execute("COMMIT");
            } catch (...) {
                db.execute("ROLLBACK");
                throw;
            }
            response.set_content(json{{"tripId", tripId}, {"processed", outcomes.size()},
                {"outcomes", outcomes}}.dump(), "application/json");
        } catch (const std::invalid_argument& exception) {
            error(response, 400, exception.what());
        } catch (const std::exception& exception) {
            handleFailure(response, exception);
        }
    });

    const int port = std::atoi(environment("PORT", "8080").c_str());
    std::cout << "UTHM Bus API listening on 0.0.0.0:" << port
              << " using database " << databasePath << '\n';
    if (!server.listen("0.0.0.0", port)) {
        std::cerr << "Unable to start HTTP server on port " << port << '\n';
        return 1;
    }
    return 0;
}
