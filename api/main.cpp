#include "BusBooking.h"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cctype>
#include <cstdlib>
#include <iostream>
#include <map>
#include <mutex>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using json = nlohmann::json;

std::string environment(const char* name, const std::string& fallback) {
    const char* value = std::getenv(name);
    return value != nullptr && *value != '\0' ? value : fallback;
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

int integerField(const json& body, const std::string& field) {
    if (!body.contains(field) || !body[field].is_number_integer()) {
        throw std::invalid_argument(field + " must be an integer.");
    }
    const long long value = body[field].get<long long>();
    if (value < 1 || value > 1000000) throw std::invalid_argument(field + " is outside the valid range.");
    return static_cast<int>(value);
}

std::string normalizedDirection(const std::string& value) {
    std::string result = value;
    std::transform(result.begin(), result.end(), result.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    if (result != "tocampus" && result != "tocollege") {
        throw std::invalid_argument("direction must be toCampus or toCollege.");
    }
    return result;
}

json tripJson(BusBookingSystem& system, const BusTrip& trip) {
    const std::vector<Route> routes = system.routes();
    const auto route = std::find_if(routes.begin(), routes.end(),
        [&](const Route& item) { return item.id == trip.routeId; });
    if (route == routes.end()) throw std::runtime_error("Trip route is not configured.");
    json stops = route->campusStops;
    json freeSeats = system.availableSeats(trip.id);
    return {
        {"id", trip.id},
        {"tripId", trip.id},
        {"routeId", trip.routeId},
        {"bus", trip.busId},
        {"busId", trip.busId},
        {"direction", trip.direction == TripDirection::ToCampus ? "toCampus" : "toCollege"},
        {"origin", trip.origin},
        {"destination", trip.destination},
        {"pickup", trip.origin},
        {"dropOff", trip.destination},
        {"date", SimulatedClock::date(trip.departure)},
        {"departureTime", SimulatedClock::time(trip.departure)},
        {"arrivalTime", SimulatedClock::time(trip.arrival)},
        {"departureAt", static_cast<long long>(trip.departure)},
        {"arrivalAt", static_cast<long long>(trip.arrival)},
        {"durationMinutes", static_cast<int>((trip.arrival - trip.departure) / 60)},
        {"capacity", trip.capacity},
        {"occupied", static_cast<int>(trip.occupiedSeats.size())},
        {"available", trip.availableSeats()},
        {"availableSeats", freeSeats},
        {"campusStops", stops},
        {"attendanceProcessed", trip.attendanceProcessed},
        {"status", trip.departure <= system.simulatedNow() ? "departed" : "scheduled"}
    };
}

json bookingJson(BusBookingSystem& system, const Booking& booking) {
    const BusTrip trip = system.trip(booking.tripId);
    return {
        {"id", booking.id},
        {"bookingId", booking.id},
        {"studentId", booking.studentId},
        {"tripId", booking.tripId},
        {"bus", trip.busId},
        {"pickup", booking.pickup},
        {"dropOff", booking.destination},
        {"destination", booking.destination},
        {"departureAt", static_cast<long long>(trip.departure)},
        {"departureTime", SimulatedClock::time(trip.departure)},
        {"arrivalTime", SimulatedClock::time(trip.arrival)},
        {"seatNumber", booking.seatNumber},
        {"status", BusBookingSystem::statusName(booking.status)}
    };
}

int errorStatus(const std::string& message) {
    const std::string lower = [&] {
        std::string value = message;
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
            return static_cast<char>(std::tolower(ch));
        });
        return value;
    }();
    if (lower.find("locked") != std::string::npos) return 403;
    if (lower.find("already") != std::string::npos ||
        lower.find("full") != std::string::npos ||
        lower.find("occupied") != std::string::npos ||
        lower.find("departed") != std::string::npos ||
        lower.find("60 minutes") != std::string::npos ||
        lower.find("after the trip departs") != std::string::npos) return 409;
    return 400;
}

void handleFailure(httplib::Response& response, const std::exception& exception) {
    std::cerr << "Request failed: " << exception.what() << '\n';
    error(response, 500, "The server could not complete the request.");
}

bool authorized(const httplib::Request& request,
                std::map<std::string, std::chrono::steady_clock::time_point>& sessions,
                std::mutex& sessionsMutex, httplib::Response& response) {
    const std::string token = request.get_header_value("X-Admin-Token");
    if (token.empty()) {
        error(response, 401, "Admin authentication is required.");
        return false;
    }
    std::lock_guard<std::mutex> lock(sessionsMutex);
    const auto session = sessions.find(token);
    if (session == sessions.end() ||
        session->second <= std::chrono::steady_clock::now()) {
        if (session != sessions.end()) sessions.erase(session);
        error(response, 401, "Admin session is invalid or expired.");
        return false;
    }
    return true;
}

std::string newAdminSession() {
    static const char digits[] = "0123456789abcdef";
    std::random_device random;
    std::string token(64, '0');
    for (char& digit : token) digit = digits[random() & 0x0f];
    return token;
}

bool constantTimeEqual(const std::string& left, const std::string& right) {
    if (left.size() != right.size()) return false;
    unsigned char difference = 0;
    for (std::size_t index = 0; index < left.size(); ++index) {
        difference |= static_cast<unsigned char>(left[index] ^ right[index]);
    }
    return difference == 0;
}

void addCorsHeaders(httplib::Response& response, const httplib::Request& request,
                    const std::string& allowedOrigin) {
    const std::string origin = request.get_header_value("Origin");
    if (!origin.empty() && (allowedOrigin == "*" || origin == allowedOrigin)) {
        response.set_header("Access-Control-Allow-Origin", origin);
        response.set_header("Vary", "Origin");
        response.set_header("Access-Control-Allow-Methods", "GET, POST, DELETE, OPTIONS");
        response.set_header("Access-Control-Allow-Headers", "Content-Type, X-Admin-Token");
    }
}

} // namespace

int main() {
    const std::string dataDirectory = environment("BUS_DATA_DIR", "data");
    const std::string allowedOrigin = environment("FRONTEND_ORIGIN", "http://localhost:8000");
    const std::string adminPin = environment("ADMIN_PIN", "");
    std::map<std::string, std::chrono::steady_clock::time_point> adminSessions;
    std::map<std::string, std::vector<std::chrono::steady_clock::time_point>> loginFailures;
    std::mutex adminSessionsMutex;
    int port = 8080;
    const std::string portText = environment("PORT", "8080");
    const auto parsedPort = std::from_chars(portText.data(), portText.data() + portText.size(), port);
    if (parsedPort.ec != std::errc() || parsedPort.ptr != portText.data() + portText.size() ||
        port < 1 || port > 65535) {
        std::cerr << "PORT must be an integer from 1 through 65535.\n";
        return 2;
    }

    try {
        BusBookingSystem system(dataDirectory);
        httplib::Server server;
        server.set_payload_max_length(64 * 1024);
        server.set_pre_routing_handler([&](const httplib::Request& request, httplib::Response& response) {
            addCorsHeaders(response, request, allowedOrigin);
            if (request.method == "OPTIONS") {
                response.status = 204;
                return httplib::Server::HandlerResponse::Handled;
            }
            return httplib::Server::HandlerResponse::Unhandled;
        });

        server.Get("/api/health", [&](const httplib::Request&, httplib::Response& response) {
            response.set_content(json{
                {"status", "ok"},
                {"service", "UTHM Pagoh Campus Bus API"},
                {"simulatedDateTime", system.simulatedDateTime()}
            }.dump(), "application/json");
        });
        server.Get("/health", [&](const httplib::Request&, httplib::Response& response) {
            response.set_content(json{
                {"status", "ok"},
                {"service", "UTHM Pagoh Campus Bus API"},
                {"simulatedDateTime", system.simulatedDateTime()}
            }.dump(), "application/json");
        });

        server.Get("/api/clock", [&](const httplib::Request&, httplib::Response& response) {
            const std::time_t now = system.simulatedNow();
            response.set_content(json{
                {"timestamp", static_cast<long long>(now)},
                {"date", SimulatedClock::date(now)},
                {"time", SimulatedClock::time(now)},
                {"dateTime", system.simulatedDateTime()},
                {"timezone", "Asia/Kuala_Lumpur"}
            }.dump(), "application/json");
        });

        server.Get("/api/routes", [&](const httplib::Request&, httplib::Response& response) {
            json result = json::array();
            for (const Route& route : system.routes()) {
                result.push_back({
                    {"id", route.id},
                    {"college", route.college},
                    {"durationMinutes", route.durationMinutes},
                    {"campusStops", route.campusStops},
                    {"frequencyMinutes", nullptr},
                    {"scheduleType", "Pagoh timetable records"},
                    {"journeyDurationIsAssumption", true}
                });
            }
            response.set_content(json{{"routes", result}, {"campusStops", system.campusStops()}}.dump(),
                                 "application/json");
        });

        server.Get("/api/trips", [&](const httplib::Request& request, httplib::Response& response) {
            try {
                const std::string date = request.has_param("date")
                    ? request.get_param_value("date")
                    : SimulatedClock::date(system.simulatedNow());
                const std::string routeId = request.has_param("routeId")
                    ? request.get_param_value("routeId") : "";
                const std::string direction = request.has_param("direction")
                    ? normalizedDirection(request.get_param_value("direction")) : "";
                json result = json::array();
                for (const BusTrip& trip : system.tripsForDate(date)) {
                    if (!routeId.empty() && trip.routeId != routeId) continue;
                    if (!direction.empty() &&
                        ((direction == "tocampus") != (trip.direction == TripDirection::ToCampus))) continue;
                    result.push_back(tripJson(system, trip));
                }
                response.set_content(json{
                    {"date", date},
                    {"simulatedDateTime", system.simulatedDateTime()},
                    {"trips", result}
                }.dump(), "application/json");
            } catch (const std::invalid_argument& exception) {
                error(response, 400, exception.what());
            } catch (const std::exception& exception) {
                handleFailure(response, exception);
            }
        });

        server.Get(R"(/api/trips/([^/]+))",
            [&](const httplib::Request& request, httplib::Response& response) {
                try {
                    response.set_content(
                        json{{"trip", tripJson(system, system.trip(request.matches[1]))}}.dump(),
                        "application/json");
                } catch (const std::invalid_argument& exception) {
                    error(response, 404, exception.what());
                } catch (const std::exception& exception) {
                    handleFailure(response, exception);
                }
            });

        server.Get(R"(/api/trips/(.+)/seats)",
            [&](const httplib::Request& request, httplib::Response& response) {
                try {
                    const BusTrip trip = system.trip(request.matches[1]);
                    json occupied = json::array();
                    for (int seat = 1; seat <= trip.capacity; ++seat) {
                        occupied.push_back({
                            {"number", seat},
                            {"available", trip.occupiedSeats.count(seat) == 0}
                        });
                    }
                    response.set_content(json{
                        {"tripId", trip.id},
                        {"capacity", trip.capacity},
                        {"available", trip.availableSeats()},
                        {"seats", occupied}
                    }.dump(), "application/json");
                } catch (const std::invalid_argument& exception) {
                    error(response, 404, exception.what());
                } catch (const std::exception& exception) {
                    handleFailure(response, exception);
                }
            });

        server.Get(R"(/api/trips/(.+)/next)",
            [&](const httplib::Request& request, httplib::Response& response) {
                try {
                    const BusTrip next = system.nextAvailableTrip(request.matches[1]);
                    response.set_content(json{{"trip", tripJson(system, next)}}.dump(),
                                         "application/json");
                } catch (const std::invalid_argument& exception) {
                    error(response, 404, exception.what());
                } catch (const std::exception& exception) {
                    handleFailure(response, exception);
                }
            });

        server.Post("/api/bookings", [&](const httplib::Request& request, httplib::Response& response) {
            std::string tripId;
            try {
                const json body = requestJson(request);
                const std::string studentId = stringField(body, "studentId");
                const std::string name = stringField(body, "name");
                tripId = stringField(body, "tripId");
                const std::string pickup = stringField(body, "pickup");
                const std::string destination = stringField(body, "destination");
                const int seatNumber = integerField(body, "seatNumber");
                const Booking booking = system.bookSeat(studentId, name, tripId, pickup,
                                                        destination, seatNumber);
                response.status = 201;
                response.set_content(json{{"booking", bookingJson(system, booking)}}.dump(),
                                     "application/json");
            } catch (const std::invalid_argument& exception) {
                json body{{"error", exception.what()}};
                if (!tripId.empty()) {
                    try {
                        const BusTrip selected = system.trip(tripId);
                        if (selected.availableSeats() == 0) {
                            body["suggestedTrip"] = tripJson(system, system.nextAvailableTrip(tripId));
                        }
                    } catch (const std::exception&) {
                    }
                }
                response.status = errorStatus(exception.what());
                response.set_content(body.dump(), "application/json");
            } catch (const std::exception& exception) {
                handleFailure(response, exception);
            }
        });

        server.Post("/api/students", [&](const httplib::Request& request, httplib::Response& response) {
            try {
                const json body = requestJson(request);
                const Student student = system.registerStudent(
                    stringField(body, "studentId"), stringField(body, "name"));
                response.status = 201;
                response.set_content(json{
                    {"studentId", student.id()},
                    {"name", student.name()},
                    {"strikes", student.noShowStrikes()},
                    {"lockUntil", static_cast<long long>(student.lockUntil())},
                    {"locked", student.isLocked(system.simulatedNow())}
                }.dump(), "application/json");
            } catch (const std::invalid_argument& exception) {
                error(response, 400, exception.what());
            } catch (const std::exception& exception) {
                handleFailure(response, exception);
            }
        });

        server.Get(R"(/api/students/([A-Za-z0-9]+)/account)",
            [&](const httplib::Request& request, httplib::Response& response) {
                try {
                    const Student student = system.studentStatus(request.matches[1]);
                    response.set_content(json{
                        {"studentId", student.id()},
                        {"name", student.name()},
                        {"strikes", student.noShowStrikes()},
                        {"lockUntil", static_cast<long long>(student.lockUntil())},
                        {"locked", student.isLocked(system.simulatedNow())}
                    }.dump(), "application/json");
                } catch (const std::invalid_argument& exception) {
                    error(response, 404, exception.what());
                } catch (const std::exception& exception) {
                    handleFailure(response, exception);
                }
            });

        server.Get("/api/bookings", [&](const httplib::Request& request, httplib::Response& response) {
            try {
                const std::string studentId = BusBookingSystem::normalizeStudentId(
                    request.get_param_value("studentId"));
                const Student student = system.studentStatus(studentId);
                json result = json::array();
                for (const Booking& booking : system.bookingsForStudent(studentId)) {
                    result.push_back(bookingJson(system, booking));
                }
                response.set_content(json{
                    {"studentId", student.id()},
                    {"name", student.name()},
                    {"strikes", student.noShowStrikes()},
                    {"lockUntil", static_cast<long long>(student.lockUntil())},
                    {"locked", student.isLocked(system.simulatedNow())},
                    {"bookings", result}
                }.dump(), "application/json");
            } catch (const std::invalid_argument& exception) {
                error(response, 404, exception.what());
            } catch (const std::exception& exception) {
                handleFailure(response, exception);
            }
        });

        server.Delete(R"(/api/bookings/(.+))",
            [&](const httplib::Request& request, httplib::Response& response) {
                try {
                    const std::string studentId = request.get_param_value("studentId");
                    const Booking booking = system.cancelBooking(studentId, request.matches[1]);
                    response.set_content(json{
                        {"status", "cancelled"},
                        {"seatNumber", booking.seatNumber},
                        {"bookingId", booking.id}
                    }.dump(), "application/json");
                } catch (const std::invalid_argument& exception) {
                    response.status = errorStatus(exception.what());
                    response.set_content(json{{"error", exception.what()}}.dump(),
                                         "application/json");
                } catch (const std::exception& exception) {
                    handleFailure(response, exception);
                }
            });

        server.Post("/api/admin/login",
            [&](const httplib::Request& request, httplib::Response& response) {
                if (adminPin.empty()) {
                    error(response, 503, "Admin login is disabled until ADMIN_PIN is configured.");
                    return;
                }
                const auto attemptTime = std::chrono::steady_clock::now();
                {
                    std::lock_guard<std::mutex> lock(adminSessionsMutex);
                    auto& failures = loginFailures[request.remote_addr];
                    failures.erase(std::remove_if(failures.begin(), failures.end(),
                        [&](const auto& time) {
                            return attemptTime - time >= std::chrono::minutes(1);
                        }), failures.end());
                    if (failures.size() >= 5) {
                        error(response, 429, "Too many admin login attempts. Try again in one minute.");
                        return;
                    }
                }
                try {
                    const json body = requestJson(request);
                    const std::string pin = stringField(body, "pin");
                    if (!constantTimeEqual(pin, adminPin)) {
                        {
                            std::lock_guard<std::mutex> lock(adminSessionsMutex);
                            loginFailures[request.remote_addr].push_back(attemptTime);
                        }
                        error(response, 401, "Incorrect admin PIN.");
                        return;
                    }
                    const std::string token = newAdminSession();
                    {
                        std::lock_guard<std::mutex> lock(adminSessionsMutex);
                        adminSessions[token] = attemptTime + std::chrono::hours(8);
                        loginFailures.erase(request.remote_addr);
                    }
                    response.set_content(json{{"token", token}, {"role", "admin"}}.dump(),
                                         "application/json");
                } catch (const std::invalid_argument& exception) {
                    error(response, 400, exception.what());
                } catch (const std::exception& exception) {
                    handleFailure(response, exception);
                }
            });

        server.Post("/api/admin/no-shows",
            [&](const httplib::Request& request, httplib::Response& response) {
                if (!authorized(request, adminSessions, adminSessionsMutex, response)) return;
                try {
                    const json body = requestJson(request);
                    const std::string tripId = stringField(body, "tripId");
                    if (!body.contains("boardedStudentIds") ||
                        !body["boardedStudentIds"].is_array()) {
                        throw std::invalid_argument("boardedStudentIds must be an array.");
                    }
                    std::vector<std::string> boarded;
                    for (const json& studentId : body["boardedStudentIds"]) {
                        if (!studentId.is_string()) {
                            throw std::invalid_argument("Every boarded Student ID must be text.");
                        }
                        boarded.push_back(studentId.get<std::string>());
                    }
                    const auto outcomes = system.processAttendance(tripId, boarded);
                    json result = json::array();
                    for (const AttendanceResult& item : outcomes) {
                        result.push_back({
                            {"studentId", item.studentId},
                            {"status", BusBookingSystem::statusName(item.status)},
                            {"strikes", item.strikes},
                            {"lockUntil", static_cast<long long>(item.lockUntil)}
                        });
                    }
                    response.set_content(json{
                        {"tripId", tripId},
                        {"processed", result.size()},
                        {"outcomes", result}
                    }.dump(), "application/json");
                } catch (const std::invalid_argument& exception) {
                    response.status = errorStatus(exception.what());
                    response.set_content(json{{"error", exception.what()}}.dump(),
                                         "application/json");
                } catch (const std::exception& exception) {
                    handleFailure(response, exception);
                }
            });

        server.Post("/api/admin/clock",
            [&](const httplib::Request& request, httplib::Response& response) {
                if (!authorized(request, adminSessions, adminSessionsMutex, response)) return;
                try {
                    const json body = requestJson(request);
                    if (body.contains("advanceSeconds")) {
                        if (!body["advanceSeconds"].is_number_integer()) {
                            throw std::invalid_argument("advanceSeconds must be an integer.");
                        }
                        system.advanceClock(body["advanceSeconds"].get<long long>());
                    } else {
                        system.setClock(stringField(body, "date"), stringField(body, "time"));
                    }
                    response.set_content(json{
                        {"dateTime", system.simulatedDateTime()},
                        {"timestamp", static_cast<long long>(system.simulatedNow())}
                    }.dump(), "application/json");
                } catch (const std::invalid_argument& exception) {
                    response.status = errorStatus(exception.what());
                    response.set_content(json{{"error", exception.what()}}.dump(),
                                         "application/json");
                } catch (const std::exception& exception) {
                    handleFailure(response, exception);
                }
            });

        server.Post("/api/admin/reset",
            [&](const httplib::Request& request, httplib::Response& response) {
                if (!authorized(request, adminSessions, adminSessionsMutex, response)) return;
                try {
                    const json body = requestJson(request);
                    if (!body.contains("confirm") || body["confirm"] != true) {
                        throw std::invalid_argument("Set confirm=true to reset demonstration data.");
                    }
                    system.resetDemoData();
                    response.set_content(json{
                        {"status", "reset"},
                        {"dateTime", system.simulatedDateTime()}
                    }.dump(), "application/json");
                } catch (const std::invalid_argument& exception) {
                    error(response, 400, exception.what());
                } catch (const std::exception& exception) {
                    handleFailure(response, exception);
                }
            });

        const char* adminRoutes[] = {"/api/admin/students", "/api/admin/bookings"};
        server.Get(adminRoutes[0], [&](const httplib::Request& request, httplib::Response& response) {
            if (!authorized(request, adminSessions, adminSessionsMutex, response)) return;
            try {
                json result = json::array();
                for (const Student& student : system.students()) {
                    result.push_back({
                        {"studentId", student.id()},
                        {"name", student.name()},
                        {"strikes", student.noShowStrikes()},
                        {"lockUntil", static_cast<long long>(student.lockUntil())},
                        {"locked", student.isLocked(system.simulatedNow())}
                    });
                }
                response.set_content(json{{"students", result}}.dump(), "application/json");
            } catch (const std::exception& exception) {
                handleFailure(response, exception);
            }
        });
        server.Get(adminRoutes[1], [&](const httplib::Request& request, httplib::Response& response) {
            if (!authorized(request, adminSessions, adminSessionsMutex, response)) return;
            try {
                json result = json::array();
                for (const Booking& booking : system.bookings()) {
                    result.push_back(bookingJson(system, booking));
                }
                response.set_content(json{{"bookings", result}}.dump(), "application/json");
            } catch (const std::exception& exception) {
                handleFailure(response, exception);
            }
        });
        server.Get("/api/admin/students/penalties",
            [&](const httplib::Request& request, httplib::Response& response) {
                if (!authorized(request, adminSessions, adminSessionsMutex, response)) return;
                try {
                    json result = json::array();
                    for (const Student& student : system.students()) {
                        if (student.noShowStrikes() == 0 &&
                            !student.isLocked(system.simulatedNow())) continue;
                        result.push_back({
                            {"studentId", student.id()},
                            {"name", student.name()},
                            {"strikes", student.noShowStrikes()},
                            {"lockUntil", static_cast<long long>(student.lockUntil())},
                            {"locked", student.isLocked(system.simulatedNow())}
                        });
                    }
                    response.set_content(json{{"students", result}}.dump(), "application/json");
                } catch (const std::exception& exception) {
                    handleFailure(response, exception);
                }
            });
        server.Get("/api/admin/trips",
            [&](const httplib::Request& request, httplib::Response& response) {
                if (!authorized(request, adminSessions, adminSessionsMutex, response)) return;
                try {
                    const std::string date = request.has_param("date")
                        ? request.get_param_value("date")
                        : SimulatedClock::date(system.simulatedNow());
                    json result = json::array();
                    for (const BusTrip& trip : system.tripsForDate(date)) {
                        result.push_back(tripJson(system, trip));
                    }
                    response.set_content(json{{"date", date}, {"trips", result}}.dump(),
                                         "application/json");
                } catch (const std::invalid_argument& exception) {
                    error(response, 400, exception.what());
                } catch (const std::exception& exception) {
                    handleFailure(response, exception);
                }
            });
        server.Get(R"(/api/admin/trips/([^/]+)/bookings)",
            [&](const httplib::Request& request, httplib::Response& response) {
                if (!authorized(request, adminSessions, adminSessionsMutex, response)) return;
                try {
                    json result = json::array();
                    for (const Booking& booking : system.bookingsForTrip(request.matches[1])) {
                        result.push_back(bookingJson(system, booking));
                    }
                    response.set_content(json{{"bookings", result}}.dump(), "application/json");
                } catch (const std::invalid_argument& exception) {
                    error(response, 404, exception.what());
                } catch (const std::exception& exception) {
                    handleFailure(response, exception);
                }
            });

        std::cout << "UTHM Pagoh Bus API listening on 0.0.0.0:" << port
                  << " with SQLite data in " << dataDirectory
                  << "; simulated clock " << system.simulatedDateTime() << '\n';
        if (!server.listen("0.0.0.0", port)) {
            std::cerr << "Unable to start HTTP server on port " << port << '\n';
            return 1;
        }
    } catch (const std::exception& exception) {
        std::cerr << "API startup failed: " << exception.what() << '\n';
        return 1;
    }
    return 0;
}
