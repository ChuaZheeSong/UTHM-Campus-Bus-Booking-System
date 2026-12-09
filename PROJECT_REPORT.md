# UTHM Campus Bus Booking System — Project Report

## 1. Project scope

The project is a C++17 bus-booking application for a UTHM Parit Raja campus demonstration. It provides an interactive terminal interface, shared booking and attendance logic, CSV persistence, a C++ HTTP API, and a static web frontend. Both the terminal program and API call the same domain system, so booking rules are not duplicated between them.

## 2. Routes and schedule

The four residential corridors are Kolej Kediaman Tun Fatimah (KKTF), Kolej Kediaman Tun Dr. Ismail (KKTDI), Kolej Kediaman Perwira, and Kolej Kediaman Taman Universiti. Trips run in both directions between a selected college and a selected campus stop: FKMP, G3, Library (PTTA), Dewan Sultan Ibrahim (DSI), FPTP, FPTV, FKAAB, FKEE, Arked, PKU, or CARE.

**Schedule disclaimer:** The configured 07:00–22:00 operating window, 20-minute frequency, and 10–25-minute travel durations are explicit project assumptions, not verified official UTHM timetable information. The system generates daily trips from these settings. A trip has one 40-seat capacity shared across its campus stops; it does not create an independent vehicle for every college/stop combination.

## 3. Object-oriented design

- `User`, `Student`, and `DriverAdmin` model shared identity, student penalties, and administrative authentication.
- `Route`, `BusTrip`, and `Booking` represent route corridors, scheduled services, and seat reservations.
- `SimulatedClock` provides the business-time source used by booking, cancellation, attendance, and account-lock rules.
- `BusBookingSystem` coordinates operations and persistence, while `ConsoleUI` handles terminal interaction.
- The HTTP API is an adapter over the same `BusBookingSystem` rules used by the terminal application.

## 4. Core rules

- Seat numbers are 1–40 and availability is reconstructed from active booking records.
- A student cannot hold duplicate active bookings on one trip, and a full trip rejects additional bookings.
- Cancellation is allowed when at least 60 full minutes remain; the exact boundary is accepted and the cancelled seat is released.
- Attendance is processed only after departure and once per trip. Confirmed bookings become `BOARDED` or `NO_SHOW`; cancelled bookings are excluded.
- Each no-show adds one strike. At three strikes, the student is locked for seven full days. On or after expiry, interaction automatically clears the lock and resets strikes.
- The simulated clock begins at 11 December 2026, 07:30 MYT and is independent of the computer clock.

## 5. Storage and testing

The application creates `routes.csv`, `trips.csv`, `students.csv`, `bookings.csv`, and `settings.csv` in its data directory. CSV values are quoted and validated; writes use temporary replacement files. Demo reset is an explicit authenticated operation and is separate from startup loading.

The self-contained C++ test executable covers generated schedules and routes, seat capacity and reuse, cancellation cutoffs, attendance and duplicate processing, strike locking/unlocking, CSV persistence and malformed data, simulated-clock persistence, and input validation. Build and test instructions are in [README.md](README.md).

## 6. Demonstration accounts

`AI230001`, `AI230002`, and `DE230011` are normal accounts. `DE230010` starts with two strikes and has a confirmed booking on the attendance demonstration trip; `CD230025` starts with three strikes and a seven-day lock. The 08:00 KKTF-to-campus trip starts with 39 genuine seeded bookings and one remaining seat. The admin/driver demonstration PIN is `2468`.

## 7. Discussion points

- **How is overbooking prevented?** A trip reserves a specific seat from its 40-seat capacity, and the shared booking system validates both the seat and active bookings before saving.
- **Why use a simulated clock?** Demonstrations and tests can reproduce exact cutoffs and lock expiry without depending on the host computer's date/time.
- **How are no-shows determined?** The driver-entered boarded IDs are compared against confirmed bookings for the selected, departed trip.
- **How does the website use the backend?** The static frontend calls the C++ API; the API does not run inside GitHub Pages.
- **Are the bus times official?** No. The frequency and schedule are clearly documented as project assumptions pending verification with UTHM.
