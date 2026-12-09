#ifndef BUS_BOOKING_H
#define BUS_BOOKING_H

#include <ctime>
#include <string>
#include <vector>

class Student {
public:
    Student();
    Student(const std::string& id, const std::string& name);

    std::string id;
    std::string name;
    int strikes;
    std::time_t lockUntil;

    bool isLocked(std::time_t now) const;
};

class Ticket {
public:
    Ticket();
    Ticket(const std::string& studentId, int tripId, int seatNumber);

    std::string studentId;
    int tripId;
    int seatNumber;
    bool active;
    bool boarded;
    bool penaltyProcessed;
};

class BusTrip {
public:
    BusTrip();
    BusTrip(int id, const std::string& routeName, const std::string& from,
            const std::string& to, std::time_t departure,
            std::time_t arrival, int capacity);

    int id;
    std::string routeName;
    std::string pickup;
    std::string dropOff;
    std::time_t departure;
    std::time_t arrival;
    int capacity;
    std::vector<bool> occupiedSeats;
};

class BusBookingSystem {
public:
    BusBookingSystem(const std::string& dataFile);
    void run();

private:
    std::string dataFile;
    std::vector<Student> students;
    std::vector<BusTrip> trips;
    std::vector<Ticket> tickets;

    void seedData();
    void loadData();
    void saveData();
    void applyTicketsToTrips();

    void studentMenu();
    void adminMenu();
    void registerOrSelectStudent();
    void showSchedule() const;
    void bookSeat();
    void cancelTicket();
    void processNoShows();

    Student* findStudent(const std::string& id);
    const Student* findStudent(const std::string& id) const;
    BusTrip* findTrip(int id);
    std::vector<Ticket*> findActiveTicketsForTrip(int tripId);

    static std::time_t makeTime(int year, int month, int day, int hour, int minute);
    static std::string formatTime(std::time_t value);
    static std::string formatDate(std::time_t value);
};

#endif
