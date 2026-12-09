# UTHM Campus Bus Booking System

A C++17 bus booking application for a course demonstration. It includes an interactive terminal program, a shared booking backend, a responsive GitHub Pages frontend, and a C++ HTTP API. The terminal program and API use the same CSV-backed domain logic.

## Important timetable note

The configured service is a **project scheduling assumption**, not a verified official UTHM Parit Raja timetable. It models four residential-college corridors, both directions, daily service from 07:00 through 22:00 at 20-minute intervals, and configurable journey durations of 10–25 minutes. Each trip has 40 seats shared across its campus stops. The campus locations and college names are project requirements; the departure frequency and service pattern have not been independently verified with UTHM.

## Terminal application

### Build and test

On Windows, run:

```bat
build.bat
```

Or build and run the test suite with CMake:

```powershell
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Run the application:

```powershell
.\build\bus_booking_system.exe
```

The executable may also be run with an isolated storage directory, which is useful for a clean demonstration:

```powershell
.\build\bus_booking_system.exe --data .\demo-data
```

With a Visual Studio multi-configuration generator, the executable is at `build\Release\bus_booking_system.exe` instead. The application creates `data\` by default, loads and saves CSV records there, and seeds the demonstration data on first run. Do not remove that folder unless you intend to delete local application data; use the authenticated **Reset Demo Data** menu action to restore the demonstration state.

### Demonstration accounts and controls

| Student ID | Initial state |
|---|---|
| `AI230001` | Normal account |
| `AI230002` | Normal account |
| `DE230010` | Two strikes; seeded on the attendance demonstration trip |
| `CD230025` | Three strikes and locked until 18 December 2026 at 07:30 MYT |
| `DE230011` | Normal account; seeded on the attendance demonstration trip |

The simulated clock starts at **11 December 2026, 07:30 MYT**. The nearly-full trip `2026-12-11-KKTF-TOC-0800` has 39 real seeded bookings and seat 40 available. The attendance demonstration trip is `2026-12-11-KKTDI-TOC-0720`; it has confirmed bookings for `DE230010` and `DE230011` and has already departed at the initial demo time.

Admin / Driver Mode requires the demonstration PIN **2468**. The PIN is provided for this course demonstration only; change the central configuration before any non-demo use. Admin mode includes attendance, account/booking reports, simulated-clock controls, and a confirmation-protected demo reset.

See [DEMO_GUIDE.md](DEMO_GUIDE.md) for a lecturer roleplay walkthrough and reset instructions.

## Web frontend and API

GitHub Pages hosts only the static website; it cannot run the C++ API. The frontend is in `docs/`, and its API URL is intentionally unset in `docs/config.js` until an API host is configured. Without that URL, the site reports that the backend is not configured rather than presenting an empty schedule as if it were real.

The API persists CSV files under `BUS_DATA_DIR` (default `data/`). For Docker Compose, configure a private `ADMIN_TOKEN` in the root `.env` file and keep the named `/data` volume persistent:

```text
ADMIN_TOKEN=replace-with-a-long-random-secret
```

Then start the API:

```powershell
docker compose up --build
```

Serve `docs/` locally on `http://localhost:8000` and configure `docs/config.js` with the API's base URL for local use. For a public deployment, use an HTTPS API host with persistent storage, set `FRONTEND_ORIGIN` to the exact Pages origin, set `BUS_DATA_DIR` to the mounted persistent directory, and configure the frontend API URL. Never put the API `ADMIN_TOKEN` in frontend code or publish real student information.

### API endpoints

| Method | Endpoint | Purpose |
|---|---|---|
| `GET` | `/api/health` | Health check |
| `GET` | `/api/clock` | Current simulated date/time |
| `GET` | `/api/routes` | Configured route corridors and stops |
| `GET` | `/api/trips` | Trips and live availability; accepts date/route/direction filters |
| `GET` | `/api/trips/{tripId}/seats` | Seat map for a trip |
| `GET` | `/api/trips/{tripId}/next` | Next available trip for the same corridor |
| `POST` | `/api/bookings` | Reserve a selected seat |
| `GET` | `/api/bookings?studentId=ID` | Student bookings and account state |
| `DELETE` | `/api/bookings/{bookingId}?studentId=ID` | Cancel a booking within the cutoff |
| `POST` | `/api/admin/no-shows` | Process driver attendance |
| `POST` | `/api/admin/clock` | Change the simulated clock |
| `POST` | `/api/admin/reset` | Restore demo records and clock |

Administrative HTTP requests require the `X-Admin-Token` header. The API does not provide production-grade student authentication; it is intended for coursework and local demonstration.

## Repository layout

- `BusBooking.h` / `BusBooking.cpp` — shared domain models, business rules, simulated clock, and CSV storage.
- `ConsoleUI.h` / `ConsoleUI.cpp` / `main.cpp` — terminal application.
- `tests.cpp` — automated backend, boundary, persistence, and input-validation tests.
- `api/` — C++ HTTP API and Docker configuration.
- `docs/` — static browser frontend.
- `PROJECT_REPORT.md` — project architecture and business-rule summary.
