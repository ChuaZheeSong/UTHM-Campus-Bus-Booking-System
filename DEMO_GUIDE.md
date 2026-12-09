# Lecturer Roleplay Demo Guide

## Start the server and terminal client

1. Build and run the test suite as shown in [README.md](README.md).
2. In a server terminal, set a private demonstration PIN and persistent database directory:

   ```powershell
   $env:ADMIN_PIN = "your-private-demo-pin"
   $env:BUS_DATA_DIR = ".\server-data"
   $env:PORT = "8080"
   .\build\api\uthm_bus_api.exe
   ```

3. In a second terminal, set the API URL and launch the terminal frontend:

   ```powershell
   $env:UTHM_API_BASE_URL = "http://127.0.0.1:8080"
   .\build\bus_booking_system.exe
   ```

4. Confirm the UI banner shows **UTHM Pagoh** and the server clock is **11 December 2026, 07:30 MYT**. The first server start seeds the demo database.

The configured route is Kolej Kediaman Pagoh ↔ Masjid Haji Muhammad Yassin. Departure times preserve the repository's historical timetable. The reverse-direction schedule and 25-minute journey duration are clearly documented project assumptions, not independently verified official information.

## Suggested walkthrough

### 1. Show the student booking flow

- Select `AI230001` in Student Mode.
- Search Friday, 11 December 2026, for the Kolej Kediaman Pagoh → Masjid Haji Muhammad Yassin direction.
- Select `2026-12-11-BAS1-0745`. It starts with 39 of 40 seats occupied.
- Reserve seat 40 and show the receipt returned after the API confirms the booking.
- Try to reserve seat 40 for another student to show that the server rejects an occupied seat.

### 2. Show cancellation and the time boundary

- Choose an unoccupied future trip such as `2026-12-11-BAS1-1015` and create a booking.
- Sign in to Admin / Driver Mode with the `ADMIN_PIN` set in the server environment.
- Set the simulated clock to exactly 60 minutes before the departure. Cancel the booking in Student Mode and show the released seat.
- Repeat on another trip with 59 minutes remaining; cancellation must be rejected.

### 3. Demonstrate attendance and the third strike

- In Admin / Driver Mode, process `2026-12-11-BAS2-0830` after it departs.
- Mark `DE230011` as boarded and leave `DE230010` absent.
- Show `DE230010` move from two to three strikes and receive a seven-day account lock.
- Select `DE230010` in Student Mode and show that the server blocks booking while the account remains locked.
- Submit attendance again for the same trip; the server must reject duplicate processing.

### 4. Demonstrate persistence and automatic unlocking

- Exit and restart both frontend and server using the same `BUS_DATA_DIR`. The database-backed booking, seat state, attendance result, and simulated time should remain.
- In the admin clock menu, set time to 18 December 2026 at 07:30 MYT.
- When `CD230025` next checks account status, the expired lock clears and the strike count resets.

### 5. Reset for another run

- Use Admin / Driver Mode → Reset Demo Data and confirm.
- Reset returns the clock and seed records to their original state, including the 39/40 bus and attendance accounts.
- Reset only affects the server's configured SQLite database; it does not delete source code or unrelated files.

## Useful seeded records

| Record | Purpose |
|---|---|
| `2026-12-11-BAS1-0745` | 39 confirmed bookings; seat 40 is free |
| `2026-12-11-BAS2-0830` | Attendance demonstration for `DE230010` and `DE230011` |
| `DE230010` | Starts with two strikes |
| `CD230025` | Starts locked until 18 December 2026 at 07:30 MYT |

Attendance accepts comma-separated IDs; enter only students who actually boarded. Any confirmed passenger omitted is recorded as a no-show.

## Website and public deployment

The static website also requires the API. `docs/config.js` intentionally remains blank because no public API has been deployed or verified. Do not claim a live public connection until a persistent backend is running, its HTTPS `/health` endpoint has been checked, and the actual URL has been configured.
