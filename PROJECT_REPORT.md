# UTHM Campus Bus Booking System - Project Report

## 1. Project scope

This project includes a responsive GitHub Pages website and a C++ REST API for UTHM campus bus reservations, as well as a terminal program for demonstration. The API manages student records, scheduled trips, bus capacity, tickets, cancellations, no-show strikes, and temporary account locks.

GitHub Pages hosts only the static website; the C++ API must run separately on a server with persistent storage. The browser communicates with it over HTTPS and JSON.

## 2. UTHM schedule and assumptions

The system uses the supplied official Pagoh bus timetable:

- Pickup: Kolej Kediaman Pagoh.
- Drop-off: Masjid Haji Muhammad Yassin.
- Six buses operate Monday-Thursday according to the `ISNIN-KHAMIS` timetable.
- Six buses operate Friday according to the `JUMAAH` timetable.
- Six additional buses provide a Friday prayer departure at 12:30.
- Saturday and Sunday have no scheduled trips in the supplied timetable.
- Capacity: 40 passengers per bus.
- Journey duration: 25 minutes, used as an application assumption because the timetable lists departure times only.

## 3. OOP structure

- `Student`: stores Student ID, name, strike count, and lock expiry.
- `Ticket`: stores a Student ID, trip ID, seat number, and booking/no-show state.
- `BusTrip`: stores route information, departure/arrival times, capacity, and occupied seats.
- `BusBookingSystem`: provides booking, cancellation, persistence, schedule, and admin operations.

The separation of data classes and the system controller demonstrates encapsulation and makes route, booking, and penalty rules easier to maintain.

## 4. Core operational rules

- Each booking reserves one seat in a 40-seat trip.
- A full trip rejects further bookings.
- Cancellation is permitted only while more than one hour remains before departure.
- Cancellation clears the exact occupied seat, making it available immediately.
- Admin/driver mode accepts the Student IDs that actually boarded.
- Every active unboarded booking receives one strike.
- The third strike automatically locks that Student ID for seven days.
- An account lock prevents new bookings until its expiry time.
- Penalty processing is tracked once per ticket to prevent repeated strikes for the same no-show.

## 5. Persistence

`bus_data.csv` persists student details, strike counts, lock expiry timestamps, and ticket state. Student and ticket records are reloaded at startup, and occupied seat information is reconstructed from active tickets.

## 6. Live roleplay checklist

1. Register or select a student.
2. View the schedule.
3. Book seats and demonstrate capacity.
4. Cancel in and outside the one-hour window.
5. Process boarded and unboarded students.
6. Trigger three strikes and show the account lock.
7. Demonstrate that the locked student cannot book.

## 7. Possible code explanation questions

- **Why use classes?** Each real-world entity owns its related state and behavior.
- **How is overbooking prevented?** Each trip has a fixed 40-element seat array and a booking checks for the first free seat.
- **How are seats reallocated?** Cancellation changes the specific seat's occupied state to free.
- **How are locks enforced?** Student `lockUntil` is compared with the current time during booking.
- **How are no-shows determined?** Active trip tickets are compared with the driver-entered boarded Student ID list.
