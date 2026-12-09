#ifndef API_CLIENT_H
#define API_CLIENT_H

#include "BusBooking.h"

#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

class ApiClient {
public:
    explicit ApiClient(std::string baseUrl);

    bool adminLogin(const std::string& pin);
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
    Student studentStatus(const std::string& studentId) const;
    std::vector<Student> students() const;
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

private:
    std::string baseUrl_;
    std::string host_;
    std::string pathPrefix_;
    int port_;
    bool secure_;
    std::string adminToken_;

    std::string endpoint(const std::string& path) const;
    std::string adminToken() const;
    std::string request(const std::string& method, const std::string& path,
                        const std::string& body = {}, bool admin = false) const;
};

#endif
