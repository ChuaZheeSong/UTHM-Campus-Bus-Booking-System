#ifndef CONSOLE_UI_H
#define CONSOLE_UI_H

#include "BusBooking.h"

#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

class ConsoleUI {
public:
    explicit ConsoleUI(BusBookingSystem& system);
    void run();

private:
    BusBookingSystem& system_;
    bool running_;
    std::string currentStudentId_;

    std::optional<std::string> prompt(const std::string& label);
    std::optional<int> number(const std::string& label, int minimum, int maximum);
    std::optional<std::string> promptDate();
    void printBanner() const;
    void studentMenu();
    void adminLogin();
    void adminMenu();
    void clockMenu();
    void registerOrSelectStudent();
    void showRoutes() const;
    void showSchedule(bool availableOnly = false);
    void searchAndBook();
    void showMyBookings();
    void cancelBooking();
    void showAccountStatus();
    void viewSeatAvailability();
    void processAttendance();
    void showStudentRecords();
    void showLockedAccounts();
    void showAllBookings();
    void resetDemoData();
    void printTrips(const std::vector<BusTrip>& trips) const;
    void printSeatMap(const BusTrip& trip) const;
    void printReceipt(const Booking& booking) const;
    std::optional<std::string> chooseTrip(const std::string& date,
                                          const Route& route,
                                          TripDirection direction);
    std::optional<std::string> chooseCampusStop() const;
    static std::string directionLabel(TripDirection direction);
    static std::vector<std::string> splitIds(const std::string& value);
};

#endif
