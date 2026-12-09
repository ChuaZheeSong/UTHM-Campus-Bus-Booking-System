#include "ApiClient.h"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <memory>
#include <stdexcept>
#include <utility>

namespace {

using json = nlohmann::json;

json parseJson(const std::string& value) {
    json result = json::parse(value, nullptr, false);
    if (result.is_discarded() || !result.is_object()) {
        throw std::runtime_error("The API returned an invalid JSON response.");
    }
    return result;
}

std::string requiredString(const json& value, const std::string& key) {
    if (!value.contains(key) || !value[key].is_string()) {
        throw std::runtime_error("The API response is missing " + key + ".");
    }
    return value[key].get<std::string>();
}

long long requiredInteger(const json& value, const std::string& key) {
    if (!value.contains(key) || !value[key].is_number_integer()) {
        throw std::runtime_error("The API response is missing numeric " + key + ".");
    }
    return value[key].get<long long>();
}

BookingStatus bookingStatus(const std::string& value) {
    std::string normalized = value;
    std::transform(normalized.begin(), normalized.end(), normalized.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (normalized == "confirmed") return BookingStatus::Confirmed;
    if (normalized == "cancelled") return BookingStatus::Cancelled;
    if (normalized == "boarded") return BookingStatus::Boarded;
    if (normalized == "no_show") return BookingStatus::NoShow;
    throw std::runtime_error("The API returned an unknown booking status.");
}

Student studentFromJson(const json& value) {
    return Student(requiredString(value, "studentId"),
        value.value("name", std::string()),
        static_cast<int>(value.value("strikes", 0)),
        static_cast<std::time_t>(value.value("lockUntil", 0LL)));
}

Booking bookingFromJson(const json& value) {
    return {
        value.value("bookingId", value.value("id", std::string())),
        value.value("studentId", std::string()),
        value.value("tripId", std::string()),
        static_cast<int>(value.value("seatNumber", 0)),
        static_cast<std::time_t>(value.value("bookedAt", 0LL)),
        bookingStatus(requiredString(value, "status")),
        value.value("pickup", std::string()),
        value.value("dropOff", value.value("destination", std::string()))
    };
}

BusTrip tripFromJson(const json& value) {
    const std::string direction = requiredString(value, "direction");
    const TripDirection tripDirection = direction == "toCampus"
        ? TripDirection::ToCampus : TripDirection::ToCollege;
    const int capacity = static_cast<int>(value.value("capacity", 40));
    std::set<int> occupied;
    if (value.contains("availableSeats") && value["availableSeats"].is_array()) {
        std::set<int> free;
        for (const json& seat : value["availableSeats"]) {
            if (seat.is_number_integer()) free.insert(seat.get<int>());
        }
        for (int seat = 1; seat <= capacity; ++seat) {
            if (free.count(seat) == 0) occupied.insert(seat);
        }
    }
    return {
        value.value("tripId", value.value("id", std::string())),
        value.value("routeId", std::string()),
        value.value("busId", value.value("bus", std::string())),
        value.value("origin", value.value("pickup", std::string())),
        value.value("destination", value.value("dropOff", std::string())),
        tripDirection,
        static_cast<std::time_t>(requiredInteger(value, "departureAt")),
        static_cast<std::time_t>(requiredInteger(value, "arrivalAt")),
        capacity,
        std::move(occupied),
        value.value("attendanceProcessed", false)
    };
}

std::string errorMessage(const httplib::Response& response) {
    const json body = json::parse(response.body, nullptr, false);
    if (!body.is_discarded() && body.is_object() && body.contains("error") &&
        body["error"].is_string()) {
        return body["error"].get<std::string>();
    }
    return "The API returned HTTP " + std::to_string(response.status) + ".";
}

} // namespace

ApiClient::ApiClient(std::string baseUrl)
    : baseUrl_(std::move(baseUrl)), port_(0), secure_(false) {
    const std::size_t separator = baseUrl_.find("://");
    if (separator == std::string::npos) {
        throw std::invalid_argument("UTHM_API_BASE_URL must start with http:// or https://.");
    }
    const std::string scheme = baseUrl_.substr(0, separator);
    if (scheme == "https") {
        secure_ = true;
        port_ = 443;
    } else if (scheme == "http") {
        port_ = 80;
    } else {
        throw std::invalid_argument("UTHM_API_BASE_URL must use HTTP or HTTPS.");
    }

    std::string authorityAndPath = baseUrl_.substr(separator + 3);
    const std::size_t pathStart = authorityAndPath.find('/');
    std::string authority = authorityAndPath.substr(0, pathStart);
    pathPrefix_ = pathStart == std::string::npos
        ? std::string() : authorityAndPath.substr(pathStart);
    while (!pathPrefix_.empty() && pathPrefix_.back() == '/') pathPrefix_.pop_back();
    if (authority.empty() || authority.find('@') != std::string::npos) {
        throw std::invalid_argument("UTHM_API_BASE_URL must contain a valid host.");
    }

    const std::size_t portSeparator = authority.rfind(':');
    if (portSeparator != std::string::npos) {
        const std::string portText = authority.substr(portSeparator + 1);
        if (portText.empty() || !std::all_of(portText.begin(), portText.end(),
                [](unsigned char ch) { return std::isdigit(ch) != 0; })) {
            throw std::invalid_argument("UTHM_API_BASE_URL contains an invalid port.");
        }
        const int parsedPort = std::stoi(portText);
        if (parsedPort < 1 || parsedPort > 65535) {
            throw std::invalid_argument("UTHM_API_BASE_URL port must be 1 through 65535.");
        }
        port_ = parsedPort;
        host_ = authority.substr(0, portSeparator);
    } else {
        host_ = std::move(authority);
    }
    if (host_.empty()) throw std::invalid_argument("UTHM_API_BASE_URL host cannot be empty.");
}

bool ApiClient::adminLogin(const std::string& pin) {
    const json response = parseJson(request("POST", "/api/admin/login",
        json{{"pin", pin}}.dump()));
    adminToken_ = requiredString(response, "token");
    return !adminToken_.empty();
}

std::time_t ApiClient::simulatedNow() const {
    return static_cast<std::time_t>(
        requiredInteger(parseJson(request("GET", "/api/clock")), "timestamp"));
}

std::string ApiClient::simulatedDateTime() const {
    return requiredString(parseJson(request("GET", "/api/clock")), "dateTime");
}

void ApiClient::advanceClock(std::int64_t seconds) {
    (void)request("POST", "/api/admin/clock", json{{"advanceSeconds", seconds}}.dump(), true);
}

void ApiClient::setClock(const std::string& date, const std::string& time) {
    (void)request("POST", "/api/admin/clock",
        json{{"date", date}, {"time", time}}.dump(), true);
}

std::vector<Route> ApiClient::routes() const {
    const json response = parseJson(request("GET", "/api/routes"));
    std::vector<Route> result;
    if (!response.contains("routes") || !response["routes"].is_array()) {
        throw std::runtime_error("The API response does not contain routes.");
    }
    for (const json& item : response["routes"]) {
        Route route{requiredString(item, "id"), requiredString(item, "college"),
            static_cast<int>(requiredInteger(item, "durationMinutes")), {}};
        if (item.contains("campusStops") && item["campusStops"].is_array()) {
            for (const json& stop : item["campusStops"]) {
                if (!stop.is_string()) throw std::runtime_error("The API returned an invalid campus stop.");
                route.campusStops.push_back(stop.get<std::string>());
            }
        }
        result.push_back(std::move(route));
    }
    return result;
}

std::vector<std::string> ApiClient::campusStops() const {
    const json response = parseJson(request("GET", "/api/routes"));
    if (!response.contains("campusStops") || !response["campusStops"].is_array()) {
        throw std::runtime_error("The API response does not contain campus stops.");
    }
    return response["campusStops"].get<std::vector<std::string>>();
}

std::vector<BusTrip> ApiClient::tripsForDate(const std::string& date) const {
    const json response = parseJson(request("GET", "/api/trips?date=" + date));
    if (!response.contains("trips") || !response["trips"].is_array()) {
        throw std::runtime_error("The API response does not contain trips.");
    }
    std::vector<BusTrip> result;
    for (const json& item : response["trips"]) result.push_back(tripFromJson(item));
    return result;
}

BusTrip ApiClient::trip(const std::string& tripId) const {
    const json response = parseJson(request("GET", "/api/trips/" + tripId));
    return tripFromJson(response.at("trip"));
}

BusTrip ApiClient::nextAvailableTrip(const std::string& tripId) const {
    const json response = parseJson(request("GET", "/api/trips/" + tripId + "/next"));
    return tripFromJson(response.at("trip"));
}

std::vector<int> ApiClient::availableSeats(const std::string& tripId) const {
    const json response = parseJson(request("GET", "/api/trips/" + tripId + "/seats"));
    if (!response.contains("seats") || !response["seats"].is_array()) {
        throw std::runtime_error("The API response does not contain seat availability.");
    }
    std::vector<int> result;
    for (const json& seat : response["seats"]) {
        if (seat.value("available", false)) result.push_back(seat.at("number").get<int>());
    }
    return result;
}

Student ApiClient::registerStudent(const std::string& studentId, const std::string& name) {
    return studentFromJson(parseJson(request("POST", "/api/students",
        json{{"studentId", studentId}, {"name", name}}.dump())));
}

Student ApiClient::studentStatus(const std::string& studentId) const {
    return studentFromJson(parseJson(request("GET", "/api/students/" + studentId + "/account")));
}

std::vector<Student> ApiClient::students() const {
    const json response = parseJson(request("GET", "/api/admin/students", {}, true));
    std::vector<Student> result;
    for (const json& item : response.at("students")) result.push_back(studentFromJson(item));
    return result;
}

std::vector<Booking> ApiClient::bookingsForStudent(const std::string& studentId) const {
    const json response = parseJson(request("GET", "/api/bookings?studentId=" + studentId));
    std::vector<Booking> result;
    for (const json& item : response.at("bookings")) result.push_back(bookingFromJson(item));
    return result;
}

std::vector<Booking> ApiClient::bookingsForTrip(const std::string& tripId) const {
    const json response = parseJson(request(
        "GET", "/api/admin/trips/" + tripId + "/bookings", {}, true));
    std::vector<Booking> result;
    for (const json& item : response.at("bookings")) result.push_back(bookingFromJson(item));
    return result;
}

std::vector<Booking> ApiClient::bookings() const {
    const json response = parseJson(request("GET", "/api/admin/bookings", {}, true));
    std::vector<Booking> result;
    for (const json& item : response.at("bookings")) result.push_back(bookingFromJson(item));
    return result;
}

Booking ApiClient::bookSeat(const std::string& studentId, const std::string& name,
                            const std::string& tripId, const std::string& pickup,
                            const std::string& destination, int seatNumber) {
    const json response = parseJson(request("POST", "/api/bookings", json{
        {"studentId", studentId}, {"name", name}, {"tripId", tripId},
        {"pickup", pickup}, {"destination", destination}, {"seatNumber", seatNumber}
    }.dump()));
    return bookingFromJson(response.at("booking"));
}

Booking ApiClient::cancelBooking(const std::string& studentId, const std::string& bookingId) {
    (void)request("DELETE", "/api/bookings/" + bookingId + "?studentId=" + studentId);
    const std::vector<Booking> records = bookingsForStudent(studentId);
    const auto found = std::find_if(records.begin(), records.end(),
        [&](const Booking& booking) { return booking.id == bookingId; });
    if (found == records.end()) {
        throw std::runtime_error("The API cancelled the booking but did not return its record.");
    }
    return *found;
}

std::vector<AttendanceResult> ApiClient::processAttendance(
    const std::string& tripId, const std::vector<std::string>& boardedStudentIds) {
    const json response = parseJson(request("POST", "/api/admin/no-shows", json{
        {"tripId", tripId}, {"boardedStudentIds", boardedStudentIds}
    }.dump(), true));
    std::vector<AttendanceResult> result;
    for (const json& item : response.at("outcomes")) {
        result.push_back({
            requiredString(item, "studentId"),
            bookingStatus(requiredString(item, "status")),
            static_cast<int>(item.value("strikes", 0)),
            static_cast<std::time_t>(item.value("lockUntil", 0LL))
        });
    }
    return result;
}

void ApiClient::resetDemoData() {
    (void)request("POST", "/api/admin/reset", json{{"confirm", true}}.dump(), true);
}

std::string ApiClient::endpoint(const std::string& path) const {
    return pathPrefix_ + path;
}

std::string ApiClient::adminToken() const {
    if (adminToken_.empty()) throw std::runtime_error("Sign in as an administrator first.");
    return adminToken_;
}

std::string ApiClient::request(const std::string& method, const std::string& path,
                               const std::string& body, bool admin) const {
    httplib::Headers headers;
    headers.emplace("Accept", "application/json");
    if (admin) headers.emplace("X-Admin-Token", adminToken());

    httplib::Result response;
    if (secure_) {
#ifdef CPPHTTPLIB_OPENSSL_SUPPORT
        httplib::SSLClient client(host_, port_);
        client.enable_server_certificate_verification(true);
        client.set_connection_timeout(5, 0);
        client.set_read_timeout(10, 0);
        client.set_write_timeout(10, 0);
        if (method == "GET") response = client.Get(endpoint(path), headers);
        else if (method == "POST") {
            headers.emplace("Content-Type", "application/json");
            response = client.Post(endpoint(path), headers, body, "application/json");
        } else if (method == "DELETE") response = client.Delete(endpoint(path), headers);
        else throw std::invalid_argument("Unsupported HTTP method.");
#else
        throw std::runtime_error(
            "This build has no TLS support. Reconfigure with OpenSSL to use an HTTPS API.");
#endif
    } else {
        httplib::Client client(host_, port_);
        client.set_connection_timeout(5, 0);
        client.set_read_timeout(10, 0);
        client.set_write_timeout(10, 0);
        if (method == "GET") response = client.Get(endpoint(path), headers);
        else if (method == "POST") {
            headers.emplace("Content-Type", "application/json");
            response = client.Post(endpoint(path), headers, body, "application/json");
        } else if (method == "DELETE") response = client.Delete(endpoint(path), headers);
        else throw std::invalid_argument("Unsupported HTTP method.");
    }
    if (!response) {
        throw std::runtime_error("Unable to reach the bus API at " + host_ + ":" +
                                 std::to_string(port_) + ".");
    }
    if (response->status < 200 || response->status >= 300) {
        const std::string message = errorMessage(*response);
        if (response->status == 400 || response->status == 404 ||
            response->status == 409 || response->status == 422) {
            throw std::invalid_argument(message);
        }
        throw std::runtime_error(message);
    }
    return response->body;
}
