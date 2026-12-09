# Lecturer Roleplay Demo Guide

## Before the demonstration

1. Build the terminal application using `build.bat` or the CMake commands in [README.md](README.md).
2. Run with a fresh demo directory if you want an isolated copy:

   ```powershell
   .\build\bus_booking_system.exe --data .\demo-data
   ```

3. Confirm the banner shows **11 December 2026, 07:30 MYT**. The first run seeds demonstration records automatically.
4. The Admin / Driver PIN for this demo is **2468**.

The configured departure frequency and service pattern are classroom project assumptions, not an official UTHM timetable.

## Suggested walkthrough

### 1. Show the student booking flow

- Enter Student Mode and select `AI230001`.
- Search the KKTF-to-campus route for 11 December 2026.
- Open the 08:00 trip `2026-12-11-KKTF-TOC-0800`.
- Show that 39 of 40 seats are occupied and seat 40 is genuinely available.
- Book seat 40 and show the generated ticket.
- Try another booking on the now-full trip to see the next available departure suggestion.

### 2. Show cancellation and exact seat reuse

- Use a separate, unoccupied future trip (for example the 09:00 KKTF-to-campus trip) and create a booking.
- Use Admin / Driver Mode → Demo Clock Controls to advance time while keeping at least 60 minutes before that trip.
- Cancel the booking in Student Mode and show the released seat.
- For the strict boundary, set the clock to exactly 60 minutes before departure and verify cancellation is accepted. At 59 minutes it must be rejected.

### 3. Demonstrate attendance and the third strike

- Return to Admin / Driver Mode and authenticate with PIN `2468`.
- Select trip `2026-12-11-KKTDI-TOC-0720`. It has already departed at the starting demo time.
- Mark `DE230011` as boarded and finish with `DONE`; leave `DE230010` absent.
- The absent confirmed booking becomes `NO_SHOW`, increasing `DE230010` from two to three strikes and locking the account for seven days.
- In Student Mode, select `DE230010` and try to book to show the lock message.

### 4. Demonstrate persistence and unlocking

- Exit and restart using the same data directory. The booking state, strike count, lock expiry, attendance flag, and simulated time should remain.
- In Admin Clock Controls, advance seven days to 18 December 2026, 07:30 MYT. When `DE230010` next interacts with the system, the account unlocks and the strikes reset to zero.

### 5. Reset for another run

- Authenticate in Admin / Driver Mode, choose **Reset Demo Data**, and confirm the prompt.
- Reset restores the initial clock, seeded students, the three-strike locked account, the two-strike attendance student, the 39/40 bus, and the original demo bookings.
- Reset only affects the application's configured data directory; it does not delete source code or unrelated files.

## Important seeded records

| Record | Purpose |
|---|---|
| `2026-12-11-KKTF-TOC-0800` | 39 confirmed bookings; seat 40 is free |
| `2026-12-11-KKTDI-TOC-0720` | Attendance demonstration; `DE230010` and `DE230011` have confirmed bookings |
| `DE230010` | Starts with two strikes |
| `CD230025` | Starts locked until 18 December 2026, 07:30 MYT |

Attendance can also accept a comma-separated list such as `AI230001, DE230011`; finish entry with `DONE`. Enter only students who actually boarded. Any confirmed passenger omitted from that list is marked as a no-show.

## Web demo note

The website requires a running API and a configured `window.BUS_API_URL` in `docs/config.js`. GitHub Pages serves only static files. Do not claim a live public site is connected until the API is deployed with persistent storage and the frontend is configured to its HTTPS URL.
