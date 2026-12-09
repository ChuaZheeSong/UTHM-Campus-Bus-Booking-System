# UTHM Pagoh Campus Bus Booking System — Project Report

## 1. Project scope and architecture

This C++17 project has a terminal frontend, a remote REST/JSON API, shared domain rules on the server, and persistent SQLite storage. The terminal program is an API client; it does not make authoritative booking, cancellation, attendance, or account-lock decisions. The static website also consumes the API. The API binds to `0.0.0.0`, reads `PORT`, reports `/health`, and stores state in a configured persistent data directory.

The API server is the sole authority for application state. SQLite transactions persist routes, stops, students, trips/attendance flags, bookings, attendance records, simulated time, and booking sequence. Database constraints reject duplicate active seat reservations and duplicate active student bookings for one trip. The server uses one process-local mutex around domain state and is designed to run as one API instance with a persistent SQLite volume.

## 2. Pagoh route and timetable

The configured Pagoh route is between **Kolej Kediaman Pagoh** and **Masjid Haji Muhammad Yassin**.

Departure times preserve the BAS 1–6 schedule recovered from the project history. Monday–Thursday and Friday have distinct timetables, Friday includes the 12:30 Solat Jumaat services, and no weekend schedule is invented. The recovered timetable lists the outbound direction only; mirroring those departure times for the return direction is a project assumption. The 25-minute journey duration is also a configurable demonstration assumption. Neither the schedule nor duration is presented as independently verified against current official UTHM information. The historical schedule is irregular and includes 22:30 and 23:00 departures, so it intentionally takes precedence over a generic 20-minute / 07:00–22:00 service model.

## 3. Object-oriented design

- `User`, `Student`, `Route`, `BusTrip`, and `Booking` model the domain records in `DomainModels.cpp`.
- `SimulatedClock` provides Malaysia-time conversion; the server persists its value for cancellation, attendance, and account-lock rules.
- `BusBookingSystem` coordinates validation, seat occupancy, attendance, and persistence on the server only.
- `SQLiteStorage` initializes the schema and commits complete state snapshots transactionally; `CSVStorage` remains available for legacy data tooling but is not used as the server's runtime authority.
- `ApiServer` exposes JSON operations. `ApiClient` communicates with it over HTTP/HTTPS, and `ConsoleUI` presents server responses without local booking fallback.

## 4. Core rules

- Each bus has 40 seats. A database partial unique index prevents two active bookings from holding the same trip seat; a second index prevents duplicate active bookings by one student on a trip.
- A booking is confirmed only after the server saves it. Cancellation is allowed when at least 60 full minutes remain, including exactly 60 minutes; cancellation at 59 minutes is rejected and the historical booking remains.
- Attendance is processed only after a trip departs and once per trip. Confirmed bookings become `BOARDED` or `NO_SHOW`; cancelled bookings are excluded.
- Each no-show adds a strike. Three strikes lock an account for seven full days. On or after expiry, the next account interaction unlocks it and resets its strike count.
- The persisted simulated clock begins at 11 December 2026, 07:30 MYT and is independent of host time.

## 5. Administration and security boundaries

Admin login compares a server-only `ADMIN_PIN` and returns a random in-memory session token. Admin endpoints require `X-Admin-Token`; static frontend code contains neither the PIN nor a configured token. Tokens expire after eight hours or when the API process restarts, and failed PIN attempts are rate-limited per client IP. The deployment remains a course demonstration, not production identity management for students.

## 6. Persistence and validation

The SQLite database is initialized automatically under `BUS_DATA_DIR` (default `data/`). Writes use `BEGIN IMMEDIATE` and commit atomically; failed database writes are returned as failures rather than success responses. Persistent volumes are required. Do not mount one SQLite database into multiple API replicas; use PostgreSQL if the service needs horizontal scaling.

The focused C++ regression tests cover Pagoh locations and schedules, both journey directions, seat capacity, cancellation boundaries, attendance idempotency, strike locking/unlocking, demo reset, SQLite persistence after restart, and competing same-seat requests. Build and run instructions are in [README.md](README.md).

## 7. Demonstration data

The clock starts at 11 December 2026, 07:30 MYT. `2026-12-11-BAS1-0745` starts with 39 confirmed passengers and one available seat. `2026-12-11-BAS2-0830` has `DE230010` (two strikes) and `DE230011` confirmed. `CD230025` starts with three strikes and a lock expiring on 18 December 2026 at 07:30 MYT. Admin PINs are configured only through the server environment.

## 8. Deployment status and discussion

The repository includes Docker/Compose deployment preparation and a static Pages frontend. The public API has not been deployed or verified, and `docs/config.js` intentionally has no API URL. A deployer must provision a persistent volume, set `ADMIN_PIN`, terminate HTTPS at a trusted host/proxy, verify `/health`, and only then configure the real HTTPS URL in the Pages frontend.

- **How is a duplicate seat prevented?** Server-side synchronized domain validation is backed by SQLite transactions and partial unique indexes.
- **Why use a simulated clock?** It makes exact cancellation cutoffs, attendance windows, and lock expirations repeatable in tests and demonstrations.
- **How are no-shows determined?** The server compares driver-submitted boarded IDs with confirmed bookings for the selected departed trip.
- **Are the bus times official?** The schedule is a project-history record, not independently verified current UTHM information; reverse departures and the 25-minute duration are assumptions.
- **Is the public API online?** No. Deployment preparation exists, but no public URL is configured or claimed.
