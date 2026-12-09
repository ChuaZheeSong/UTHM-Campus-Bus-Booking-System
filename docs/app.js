(() => {
  const $ = (selector) => document.querySelector(selector);
  const apiBase = String(window.BUS_API_URL || "").trim().replace(/\/+$/, "");
  const dateInput = $("#travel-date");
  let trips = [];
  let selectedTrip = null;
  let toastTimer;

  function localDateValue(date = new Date()) {
    const parts = new Intl.DateTimeFormat("en-CA", {
      timeZone: "Asia/Kuala_Lumpur",
      year: "numeric",
      month: "2-digit",
      day: "2-digit"
    }).formatToParts(date);
    const dateParts = Object.fromEntries(parts.map((part) => [part.type, part.value]));
    return `${dateParts.year}-${dateParts.month}-${dateParts.day}`;
  }

  function setMessage(element, message, isError = false) {
    element.textContent = message;
    element.classList.toggle("error", isError);
  }

  function notify(message) {
    const toast = $("#toast");
    toast.textContent = message;
    toast.classList.add("visible");
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => toast.classList.remove("visible"), 3500);
  }

  async function api(path, options = {}) {
    if (!apiBase) throw new Error("The C++ API URL is not configured. Set BUS_API_URL in docs/config.js and redeploy.");
    const headers = { ...(options.headers || {}) };
    if (options.body) headers["Content-Type"] = "application/json";
    const response = await fetch(`${apiBase}${path}`, {
      ...options,
      headers
    });
    const payload = await response.json().catch(() => ({}));
    if (!response.ok) throw new Error(payload.error || `Request failed (${response.status}).`);
    return payload;
  }

  function prettyDate(date) {
    return new Intl.DateTimeFormat(undefined, {
      weekday: "long",
      month: "long",
      day: "numeric",
      year: "numeric",
      timeZone: "Asia/Kuala_Lumpur"
    }).format(new Date(`${date}T12:00:00Z`));
  }

  function timeForTrip(trip) {
    return trip.departureTime;
  }

  function updateApiStatus(online, text) {
    $("#api-status").className = `status-dot ${online ? "online" : "offline"}`;
    $("#api-status-text").textContent = text;
  }

  function renderSchedule() {
    const list = $("#schedule-list");
    list.replaceChildren();
    $("#schedule-caption").textContent = prettyDate(dateInput.value);
    $("#hero-trip-count").textContent = String(trips.length).padStart(2, "0");

    if (!trips.length) {
      const empty = document.createElement("div");
      empty.className = "empty-state";
      empty.textContent = "No buses are scheduled for this date. The supplied timetable has weekday service only.";
      list.append(empty);
      renderAdminOptions();
      return;
    }

    trips.forEach((trip) => {
      const card = document.createElement("article");
      card.className = "trip-card";
      const time = document.createElement("div");
      time.className = "trip-time";
      const departure = document.createElement("strong");
      departure.textContent = timeForTrip(trip);
      const arrival = document.createElement("small");
      arrival.textContent = `Arrives ${trip.arrivalTime}`;
      time.append(departure, arrival);

      const route = document.createElement("div");
      route.innerHTML = `<div class="trip-bus"></div><div class="trip-route"></div>`;
      route.querySelector(".trip-bus").textContent = trip.bus;
      route.querySelector(".trip-route").textContent = `${trip.pickup} → ${trip.dropOff}`;

      const availability = document.createElement("div");
      availability.className = "trip-availability";
      const count = document.createElement("span");
      count.className = `seat-count ${trip.available === 0 ? "full" : ""}`;
      count.textContent = trip.available === 0 ? "FULL" : `${trip.available} seats left`;
      const button = document.createElement("button");
      button.type = "button";
      button.className = "button button-primary";
      button.textContent = "Select";
      button.disabled = trip.available === 0 || trip.departureAt * 1000 <= Date.now();
      button.addEventListener("click", () => selectTrip(trip));
      availability.append(count, button);
      card.append(time, route, availability);
      list.append(card);
    });
    renderAdminOptions();
  }

  function renderAdminOptions() {
    const select = $("#admin-trip");
    const previous = select.value;
    select.replaceChildren(new Option("Select a scheduled trip", ""));
    trips.forEach((trip) => {
      const option = new Option(`${trip.bus} · ${trip.departureTime} · ${trip.available} seats`, trip.id);
      select.add(option);
    });
    if (trips.some((trip) => trip.id === previous)) select.value = previous;
  }

  function selectTrip(trip) {
    selectedTrip = trip;
    $("#selected-trip").textContent =
      `${trip.bus} · ${trip.departureTime} · ${trip.pickup} to ${trip.dropOff}`;
    $("#booking").scrollIntoView({ behavior: "smooth", block: "start" });
    $("#student-id").focus({ preventScroll: true });
  }

  async function loadSchedule() {
    const message = $("#schedule-message");
    message.hidden = true;
    $("#schedule-list").innerHTML = '<div class="empty-state">Loading the official timetable…</div>';
    try {
      const result = await api(`/api/trips?date=${encodeURIComponent(dateInput.value)}`);
      trips = result.trips;
      renderSchedule();
    } catch (error) {
      trips = [];
      renderSchedule();
      message.textContent = error.message;
      message.hidden = false;
      updateApiStatus(false, "API unavailable");
    }
  }

  async function checkApi() {
    if (!apiBase) {
      updateApiStatus(false, "API not configured");
      $("#backend-help").textContent =
        "Set the public HTTPS URL of your separately hosted C++ API in docs/config.js, then redeploy GitHub Pages.";
      return;
    }
    try {
      await api("/api/health");
      updateApiStatus(true, "API connected");
      $("#backend-help").textContent = `Connected to ${apiBase}. Bookings and seat availability are stored by the C++ backend.`;
    } catch (error) {
      updateApiStatus(false, "API unavailable");
      $("#backend-help").textContent = error.message;
    }
  }

  $("#booking-form").addEventListener("submit", async (event) => {
    event.preventDefault();
    const message = $("#booking-message");
    if (!selectedTrip) {
      setMessage(message, "Choose a departure from the schedule first.", true);
      return;
    }
    try {
      const result = await api("/api/bookings", {
        method: "POST",
        body: JSON.stringify({
          studentId: $("#student-id").value.trim(),
          name: $("#student-name").value.trim(),
          tripId: selectedTrip.id
        })
      });
      setMessage(message, `Seat ${result.seatNumber} is reserved. Booking reference: ${result.bookingId}`);
      $("#lookup-id").value = result.studentId;
      selectedTrip = null;
      $("#selected-trip").innerHTML = '<span class="trip-placeholder">Choose a bus departure from the schedule.</span>';
      await Promise.all([loadSchedule(), loadBookings(result.studentId)]);
      notify(`Seat ${result.seatNumber} confirmed.`);
    } catch (error) {
      setMessage(message, error.message, true);
    }
  });

  async function loadBookings(studentId) {
    const message = $("#lookup-message");
    const list = $("#booking-list");
    const summary = $("#account-summary");
    message.textContent = "";
    list.replaceChildren();
    try {
      const result = await api(`/api/bookings?studentId=${encodeURIComponent(studentId.trim())}`);
      const isLocked = result.lockUntil * 1000 > Date.now();
      summary.hidden = false;
      summary.textContent = `${result.studentId} · ${result.strikes} no-show strike${result.strikes === 1 ? "" : "s"}`
        + (isLocked ? ` · Account locked until ${new Date(result.lockUntil * 1000).toLocaleString()}` : "");
      if (!result.bookings.length) {
        list.innerHTML = '<div class="empty-state">No bookings found for this Student ID.</div>';
        return;
      }
      result.bookings.forEach((booking) => {
        const item = document.createElement("article");
        item.className = "booking-item";
        const details = document.createElement("div");
        const tripDate = new Date(booking.departureAt * 1000);
        const heading = document.createElement("strong");
        heading.textContent = `${booking.bus} · Seat ${booking.seatNumber}`;
        const description = document.createElement("p");
          description.textContent = `${tripDate.toLocaleDateString([], { timeZone: "Asia/Kuala_Lumpur" })} at ${tripDate.toLocaleTimeString([], { hour: "2-digit", minute: "2-digit", timeZone: "Asia/Kuala_Lumpur" })} · ${booking.id}`;
        details.append(heading, description);
        const action = booking.status === "booked" ? document.createElement("button") : document.createElement("span");
        if (booking.status === "booked") {
          action.className = "button";
          action.textContent = "Cancel";
          action.addEventListener("click", async () => {
            if (!window.confirm("Cancel this bus booking?")) return;
            try {
              const cancelled = await api(`/api/bookings/${encodeURIComponent(booking.id)}?studentId=${encodeURIComponent(result.studentId)}`, { method: "DELETE" });
              notify(`Booking cancelled. Seat ${cancelled.seatNumber} is available again.`);
              await Promise.all([loadBookings(result.studentId), loadSchedule()]);
            } catch (error) {
              notify(error.message);
            }
          });
        } else {
          action.className = "booking-status";
          action.textContent = booking.status.replace("_", " ");
        }
        item.append(details, action);
        list.append(item);
      });
    } catch (error) {
      summary.hidden = true;
      setMessage(message, error.message, true);
    }
  }

  $("#lookup-form").addEventListener("submit", async (event) => {
    event.preventDefault();
    await loadBookings($("#lookup-id").value);
  });

  $("#admin-form").addEventListener("submit", async (event) => {
    event.preventDefault();
    const message = $("#admin-message");
    const boardedStudentIds = $("#boarded-ids").value.split(",").map((id) => id.trim().toUpperCase()).filter(Boolean);
    try {
      const result = await api("/api/admin/no-shows", {
        method: "POST",
        headers: { "X-Admin-Token": $("#admin-token").value },
        body: JSON.stringify({ tripId: $("#admin-trip").value, boardedStudentIds })
      });
      const noShows = result.outcomes.filter((entry) => entry.status === "no_show").length;
      setMessage(message, `Processed ${result.processed} passenger(s); ${noShows} no-show strike(s) issued.`);
      notify("Passenger list processed.");
    } catch (error) {
      setMessage(message, error.message, true);
    }
  });

  dateInput.value = localDateValue();
  dateInput.addEventListener("change", () => {
    selectedTrip = null;
    $("#selected-trip").innerHTML = '<span class="trip-placeholder">Choose a bus departure from the schedule.</span>';
    loadSchedule();
  });
  checkApi();
  loadSchedule();
})();
