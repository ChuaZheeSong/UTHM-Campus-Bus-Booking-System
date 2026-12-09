# UTHM Campus Bus Booking System

The project includes a responsive website for GitHub Pages and a separate C++ REST API. GitHub Pages is a static host and cannot run a C++ server; the API must be deployed to a server/container host. The original C++ terminal program is also retained for the course roleplay.

## Website deployment

1. In GitHub, open **Settings > Pages** and set the build source to **GitHub Actions**.
2. Deploy the C++ API to a host that supports Docker. The API needs a persistent `/data` volume for SQLite.
3. Configure the API host with:
   - `PORT`: the port supplied by the host (commonly `8080`).
   - `BUS_DB_PATH`: `/data/bus_booking.sqlite3`.
   - `FRONTEND_ORIGIN`: the exact Pages origin, for example `https://chuazheesong.github.io` (no trailing slash).
   - `ADMIN_TOKEN`: a long, private secret; never put it in the website source.
4. Set `window.BUS_API_URL` in `docs/config.js` to the public **HTTPS** API URL, then push the change to `main`. The Pages workflow publishes `docs/`.
5. Confirm the API responds at `https://YOUR-API-HOST/api/health`.

The API container can be built from the repository root with:

```sh
docker build -f api/Dockerfile -t uthm-bus-api .
```

For local development, create a root `.env` containing `ADMIN_TOKEN=your-local-secret`, start the API with `docker compose up --build`, then serve `docs/` on port 8000 (for example `python -m http.server 8000 --directory docs`). Local CORS is preconfigured for `http://localhost:8000`.

The website supports date-specific timetable lookup, seat booking, booking lookup/cancellation, and a token-protected driver no-show form. Student ID/name are demo identity fields, not account authentication. Do not use this implementation to store sensitive student data or treat it as a production identity system without adding proper authentication and authorization.

### API endpoints

| Method | Endpoint | Purpose |
| --- | --- | --- |
| `GET` | `/api/health` | Service health check |
| `GET` | `/api/trips?date=YYYY-MM-DD` | Timetable and live seat availability |
| `POST` | `/api/bookings` | Reserve the next available seat |
| `GET` | `/api/bookings?studentId=ID` | Look up tickets and strike/lock status |
| `DELETE` | `/api/bookings/{bookingId}?studentId=ID` | Cancel an eligible ticket |
| `POST` | `/api/admin/no-shows` | Record the boarded list after a trip |

Booking and no-show requests use JSON. The no-show endpoint requires the `X-Admin-Token` header. The API applies the one-hour cancellation cutoff, 40-seat limit, and 7-day lock after three strikes.

## Terminal application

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

## Bus timetable

The live schedule comes from the supplied Kolej Kediaman Pagoh timetable:

- Monday-Thursday: BAS 1 to BAS 6 use the `ISNIN-KHAMIS` departure times.
- Friday: BAS 1 to BAS 6 use the `JUMAAH` departure times.
- Friday prayer: six additional buses depart at 12:30 for Solat Jumaat.
- Route: Kolej Kediaman Pagoh to Masjid Haji Muhammad Yassin.
- Saturday and Sunday: no timetable entries are supplied.

## 10-minute roleplay flow

1. Student registers and views the schedule.
2. Student books a seat; the system reports a specific seat number.
3. Book the same trip until all 40 seats are full to demonstrate full-bus handling.
4. Cancel a ticket more than 1 hour before departure and immediately check that its seat is free.
5. Attempt cancellation less than 1 hour before departure and show the rejection.
6. Admin mode processes no-shows for a trip by entering unboarded Student IDs.
7. Repeat no-shows twice more to reach three strikes and show the 7-day lock.
8. Return to Student mode and attempt a new booking with the locked Student ID.
