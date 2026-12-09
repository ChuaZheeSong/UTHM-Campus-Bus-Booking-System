# UTHM Campus Bus Booking System

Terminal-based C++ application for the DAE20103 group project.

## Build

On Windows with CMake and a C++ compiler:

```bat
build.bat
```

Direct C++ build:

```bat
g++ -std=c++11 -Wall -Wextra -pedantic main.cpp BusBooking.cpp -o bus_booking_system.exe
```

Run:

```bat
bus_booking_system.exe
```

Data is automatically loaded from and saved to `bus_data.csv`.

## Demonstration accounts

- `AI230001` - Demo Student 1
- `AI230002` - Demo Student 2
- `AI230003` - Demo Student 3

For a new account, choose Student mode, then Register / Select student.

## 10-minute roleplay flow

1. Student registers and views the schedule.
2. Student books a seat; the system reports a specific seat number.
3. Book the same trip until all 40 seats are full to demonstrate full-bus handling.
4. Cancel a ticket more than 1 hour before departure and immediately check that its seat is free.
5. Attempt cancellation less than 1 hour before departure and show the rejection.
6. Admin mode processes no-shows for a trip by entering unboarded Student IDs.
7. Repeat no-shows twice more to reach three strikes and show the 7-day lock.
8. Return to Student mode and attempt a new booking with the locked Student ID.
