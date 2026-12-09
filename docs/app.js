(() => {
  const $ = (selector) => document.querySelector(selector);
  const apiBase = String(window.BUS_API_URL || "").trim().replace(/\/+$/, "");
  const dateInput = $("#travel-date");
  const state = {
    routes: [],
    trips: [],
    selectedTrip: null,
    selectedSeat: null,
    clock: null,
    adminToken: ""
  };
  let toastTimer;

  function setMessage(element, message, isError = false) {
    element.textContent = message;
    element.classList.toggle("error", isError);
  }

  function notify(message) {
    const toast = $("#toast");
    toast.textContent = message;
    toast.classList.add("visible");
    window.clearTimeout(toastTimer);
    toastTimer = window.setTimeout(() => toast.classList.remove("visible"), 3500);
  }

  async function api(path, options = {}) {
    if (!apiBase) {
      throw new Error("Backend URL is not configured. Set BUS_API_URL in docs/config.js after deploying an API.");
    }
    const headers = new Headers(options.headers || {});
    if (options.body && !headers.has("Content-Type")) headers.set("Content-Type", "application/json");
    const response = await fetch(`${apiBase}${path}`, { ...options, headers });
    const payload = await response.json().catch(() => ({}));
    if (!response.ok) {
      const error = new Error(payload.error || `Request failed (${response.status}).`);
      error.payload = payload;
      error.status = response.status;
      throw error;
    }
    return payload;
  }

  function adminHeaders() {
    return { "X-Admin-Token": state.adminToken };
  }

  function currentRoute() {
    return state.routes.find((route) => route.id === $("#route-select").value) || null;
  }

  function fillRouteSelect() {
    const select = $("#route-select");
    select.replaceChildren();
    for (const route of state.routes) {
      const option = document.createElement("option");
      option.value = route.id;
      option.textContent = `${route.id} · ${route.college}`;
      select.append(option);
    }
  }

  function fillLocations() {
    const trip = state.selectedTrip;
    const route = trip && state.routes.find((item) => item.id === trip.routeId);
    const pickup = $("#pickup-select");
    const destination = $("#destination-select");
    pickup.replaceChildren();
    destination.replaceChildren();
    if (!trip || !route) return;

    const addOption = (select, value) => {
      const option = document.createElement("option");
      option.value = value;
      option.textContent = value;
      select.append(option);
    };
    if (trip.direction === "toCampus") {
      addOption(pickup, route.college);
      pickup.disabled = true;
      for (const stop of route.campusStops) addOption(destination, stop);
      destination.disabled = false;
    } else {
      for (const stop of route.campusStops) addOption(pickup, stop);
      addOption(destination, route.college);
      pickup.disabled = false;
      destination.disabled = true;
    }
  }

  function renderSchedule() {
    const list = $("#schedule-list");
    list.replaceChildren();
    $("#hero-trip-count").textContent = String(state.trips.length);
    $("#schedule-caption").textContent =
      `${state.trips.length} departures · ${dateInput.value} · Malaysia time`;
    if (state.trips.length === 0) {
      const empty = document.createElement("div");
      empty.className = "empty-state";
      empty.textContent = "No trips are scheduled for this route, direction, and date.";
      list.append(empty);
      return;
    }
    for (const trip of state.trips) {
      const card = document.createElement("article");
      card.className = "trip-card";
      const time = document.createElement("div");
      time.className = "trip-time";
      const departure = document.createElement("strong");
      departure.textContent = trip.departureTime;
      const arrival = document.createElement("small");
      arrival.textContent = `arrive ${trip.arrivalTime}`;
      time.append(departure, arrival);

      const info = document.createElement("div");
      const bus = document.createElement("div");
      bus.className = "trip-bus";
      bus.textContent = trip.busId;
      const route = document.createElement("div");
      route.className = "trip-route";
      route.textContent = `${trip.origin} → ${trip.destination} · ${trip.durationMinutes} min`;
      info.append(bus, route);

      const availability = document.createElement("div");
      availability.className = "trip-availability";
      const count = document.createElement("span");
      const departed = trip.status === "departed";
      const full = trip.available === 0;
      count.className = `seat-count${full || departed ? " full" : ""}`;
      count.textContent = departed
        ? "Departed"
        : `${trip.available}/${trip.capacity} seats available`;
      const button = document.createElement("button");
      button.className = "button button-dark";
      button.type = "button";
      button.textContent = departed
        ? "Departed"
        : state.selectedTrip?.id === trip.id ? "Selected" : full ? "Next bus" : "Choose";
      button.disabled = departed;
      if (full && !departed) button.title = "This bus is full; choose a later departure.";
      button.addEventListener("click", async () => {
        if (!full) {
          selectTrip(trip);
          return;
        }
        try {
          const next = await api(`/api/trips/${encodeURIComponent(trip.id)}/next`);
          selectTrip(next.trip);
          notify(`Full bus. Selected next departure at ${next.trip.departureTime}.`);
        } catch (error) {
          notify(error.message);
        }
      });
      availability.append(count, button);
      card.append(time, info, availability);
      list.append(card);
    }
  }

  async function loadSchedule() {
    if (!apiBase || !dateInput.value || !currentRoute()) return;
    const message = $("#schedule-message");
    message.hidden = true;
    const params = new URLSearchParams({
      date: dateInput.value,
      routeId: $("#route-select").value,
      direction: $("#direction-select").value
    });
    try {
      const result = await api(`/api/trips?${params}`);
      state.trips = result.trips;
      renderSchedule();
    } catch (error) {
      state.trips = [];
      renderSchedule();
      message.textContent = error.message;
      message.hidden = false;
      message.classList.add("error");
    }
    await loadAdminTrips();
  }

  function selectTrip(trip) {
    state.selectedTrip = trip;
    state.selectedSeat = null;
    const route = state.routes.find((item) => item.id === trip.routeId);
    $("#route-select").value = trip.routeId;
    $("#direction-select").value = trip.direction;
    $("#selected-trip").textContent =
      `${trip.busId} · ${trip.origin} → ${trip.destination} · ${trip.date} · ${trip.departureTime}–${trip.arrivalTime}`;
    $("#chosen-seat").textContent = "Select an available seat.";
    fillLocations();
    renderSeatMap(trip);
    renderSchedule();
    $("#booking").scrollIntoView({ behavior: "smooth", block: "start" });
    if (!route) notify("The route for this trip is not configured.");
  }

  function renderSeatMap(trip) {
    const map = $("#seat-map");
    map.replaceChildren();
    const available = new Set(trip.availableSeats);
    for (let seat = 1; seat <= trip.capacity; seat += 1) {
      const button = document.createElement("button");
      button.type = "button";
      button.className = `seat-button${available.has(seat) ? "" : " occupied"}`;
      button.textContent = available.has(seat) ? String(seat).padStart(2, "0") : "XX";
      button.disabled = !available.has(seat);
      button.setAttribute("aria-label", available.has(seat) ? `Seat ${seat}, available` : `Seat ${seat}, occupied`);
      button.addEventListener("click", () => {
        state.selectedSeat = seat;
        map.querySelectorAll(".seat-button").forEach((item) => item.classList.remove("selected"));
        button.classList.add("selected");
        $("#chosen-seat").textContent = `Selected seat ${seat}.`;
      });
      map.append(button);
    }
  }

  function showReceipt(booking) {
    const trip = state.selectedTrip;
    const box = document.createElement("div");
    box.className = "booking-receipt";
    const lines = [
      "Booking confirmed",
      `Booking ID: ${booking.bookingId}`,
      `Student ID: ${booking.studentId}`,
      `Bus: ${trip.busId}`,
      `From: ${booking.pickup}`,
      `To: ${booking.dropOff}`,
      `Seat: ${booking.seatNumber}`,
      `Departure: ${trip.date} ${trip.departureTime} MYT`,
      `Arrival: ${trip.arrivalTime} MYT`,
      "Cancellation: at least 60 minutes before departure"
    ];
    for (const line of lines) {
      const paragraph = document.createElement("p");
      paragraph.textContent = line;
      box.append(paragraph);
    }
    const target = $("#booking-message");
    target.replaceChildren(box);
    target.classList.remove("error");
  }

  async function refreshClock() {
    const result = await api("/api/clock");
    state.clock = result;
    $("#simulated-clock").textContent = result.dateTime;
    $("#clock-date").value = result.date;
    $("#clock-time").value = result.time;
    if (dateInput.value !== result.date) dateInput.value = result.date;
  }

  async function loadAdminTrips() {
    if (!apiBase || !dateInput.value) return;
    const select = $("#admin-trip");
    const selected = select.value;
    try {
      const result = await api(`/api/trips?date=${encodeURIComponent(dateInput.value)}`);
      const choices = result.trips.filter((trip) => trip.status === "departed" && !trip.attendanceProcessed);
      select.replaceChildren();
      const placeholder = document.createElement("option");
      placeholder.value = "";
      placeholder.textContent = choices.length ? "Select a departed trip" : "No unprocessed departed trips";
      select.append(placeholder);
      for (const trip of choices) {
        const option = document.createElement("option");
        option.value = trip.id;
        option.textContent = `${trip.id} · ${trip.departureTime} · ${trip.busId}`;
        select.append(option);
      }
      if (choices.some((trip) => trip.id === selected)) select.value = selected;
    } catch (error) {
      setMessage($("#admin-message"), error.message, true);
    }
  }

  async function lookupBookings(studentId) {
    const result = await api(`/api/bookings?studentId=${encodeURIComponent(studentId.trim())}`);
    const summary = $("#account-summary");
    summary.hidden = false;
    const lockedUntil = result.locked
      ? ` · LOCKED until ${new Date(result.lockUntil * 1000).toLocaleString("en-MY", { timeZone: "Asia/Kuala_Lumpur" })}`
      : "";
    summary.textContent = `${result.name} · ${result.strikes}/3 no-show strikes${lockedUntil}`;

    const list = $("#booking-list");
    list.replaceChildren();
    for (const booking of result.bookings) {
      const item = document.createElement("article");
      item.className = "booking-item";
      const detail = document.createElement("div");
      const title = document.createElement("strong");
      title.textContent = `${booking.bookingId} · seat ${booking.seatNumber} · ${booking.status.replace("_", " ")}`;
      const description = document.createElement("p");
      description.textContent = `${booking.tripId} · ${booking.pickup} → ${booking.dropOff} · ${booking.departureTime}`;
      detail.append(title, description);
      item.append(detail);
      if (booking.status === "confirmed") {
        const button = document.createElement("button");
        button.className = "button";
        button.type = "button";
        button.textContent = "Cancel";
        button.addEventListener("click", async () => {
          try {
            await api(`/api/bookings/${encodeURIComponent(booking.bookingId)}?studentId=${encodeURIComponent(studentId.trim())}`, {
              method: "DELETE"
            });
            setMessage($("#lookup-message"), `Booking cancelled. Seat ${booking.seatNumber} is available again.`);
            await lookupBookings(studentId);
            await loadSchedule();
          } catch (error) {
            setMessage($("#lookup-message"), error.message, true);
          }
        });
        item.append(button);
      }
      list.append(item);
    }
  }

  async function initialize() {
    if (!apiBase) {
      $("#api-status").classList.add("offline");
      $("#api-status-text").textContent = "API not configured";
      $("#simulated-clock").textContent = "Unavailable (API not configured)";
      $("#schedule-caption").textContent = "Connect the backend to load the schedule.";
      const message = $("#schedule-message");
      message.textContent = "The backend URL is missing. Set BUS_API_URL in docs/config.js after deploying the API; an empty schedule here does not mean there are no services.";
      message.hidden = false;
      message.classList.add("error");
      $("#schedule-list").replaceChildren();
      return;
    }
    try {
      await api("/api/health");
      const routeResult = await api("/api/routes");
      state.routes = routeResult.routes;
      fillRouteSelect();
      await refreshClock();
      $("#api-status").classList.add("online");
      $("#api-status-text").textContent = "API connected";
      await loadSchedule();
    } catch (error) {
      $("#api-status").classList.add("offline");
      $("#api-status-text").textContent = "API unavailable";
      $("#simulated-clock").textContent = "Unavailable (API offline)";
      $("#schedule-caption").textContent = "Unable to load trips.";
      $("#schedule-message").textContent = error.message;
      $("#schedule-message").hidden = false;
      $("#schedule-message").classList.add("error");
    }
  }

  $("#booking-form").addEventListener("submit", async (event) => {
    event.preventDefault();
    const target = $("#booking-message");
    target.replaceChildren();
    target.classList.remove("error");
    if (!state.selectedTrip) return setMessage(target, "Choose a trip first.", true);
    if (!state.selectedSeat) return setMessage(target, "Select an available seat from the seat map.", true);
    try {
      const result = await api("/api/bookings", {
        method: "POST",
        body: JSON.stringify({
          studentId: $("#student-id").value,
          name: $("#student-name").value,
          tripId: state.selectedTrip.id,
          pickup: $("#pickup-select").value,
          destination: $("#destination-select").value,
          seatNumber: state.selectedSeat
        })
      });
      showReceipt(result.booking);
      $("#lookup-id").value = result.booking.studentId;
      state.selectedSeat = null;
      await loadSchedule();
      const refreshed = state.trips.find((trip) => trip.id === result.booking.tripId);
      if (refreshed) selectTrip(refreshed);
    } catch (error) {
      const suggestion = error.payload?.suggestedTrip;
      setMessage(target, suggestion
        ? `${error.message} Next available trip: ${suggestion.id} at ${suggestion.departureTime}.`
        : error.message, true);
      if (state.selectedTrip) {
        const result = await api(`/api/trips?date=${encodeURIComponent(state.selectedTrip.date)}&routeId=${encodeURIComponent(state.selectedTrip.routeId)}&direction=${encodeURIComponent(state.selectedTrip.direction)}`).catch(() => null);
        if (result) {
          state.trips = result.trips;
          renderSchedule();
        }
      }
    }
  });

  $("#admin-login").addEventListener("click", async () => {
    try {
      const result = await api("/api/admin/login", {
        method: "POST",
        body: JSON.stringify({ pin: $("#admin-pin").value })
      });
      state.adminToken = result.token;
      $("#admin-pin").value = "";
      setMessage($("#admin-message"), "Admin sign-in successful.");
      await loadAdminTrips();
    } catch (error) {
      state.adminToken = "";
      setMessage($("#admin-message"), error.message, true);
    }
  });

  $("#lookup-form").addEventListener("submit", async (event) => {
    event.preventDefault();
    setMessage($("#lookup-message"), "");
    try {
      await lookupBookings($("#lookup-id").value);
    } catch (error) {
      $("#account-summary").hidden = true;
      $("#booking-list").replaceChildren();
      setMessage($("#lookup-message"), error.message, true);
    }
  });

  $("#admin-form").addEventListener("submit", async (event) => {
    event.preventDefault();
    if (!state.adminToken) {
      return setMessage($("#admin-message"), "Sign in with the server admin PIN first.", true);
    }
    try {
      const result = await api("/api/admin/no-shows", {
        method: "POST",
        headers: adminHeaders(),
        body: JSON.stringify({
          tripId: $("#admin-trip").value,
          boardedStudentIds: $("#boarded-ids").value.split(",").map((id) => id.trim()).filter(Boolean)
        })
      });
      const summary = result.outcomes.map((item) =>
        `${item.studentId}: ${item.status.replace("_", " ")}${item.strikes ? ` (${item.strikes}/3 strikes)` : ""}`
      ).join(" · ") || "No confirmed bookings to process.";
      setMessage($("#admin-message"), summary);
      await loadAdminTrips();
    } catch (error) {
      setMessage($("#admin-message"), error.message, true);
    }
  });

  document.querySelectorAll("[data-clock-seconds]").forEach((button) => {
    button.addEventListener("click", async () => {
      try {
        const seconds = Number(button.dataset.clockSeconds);
        await api("/api/admin/clock", {
          method: "POST",
          headers: adminHeaders(),
          body: JSON.stringify({ advanceSeconds: seconds })
        });
        await refreshClock();
        await loadSchedule();
        notify("Simulated clock updated.");
      } catch (error) {
        setMessage($("#admin-message"), error.message, true);
      }
    });
  });

  $("#clock-set").addEventListener("click", async () => {
    try {
      await api("/api/admin/clock", {
        method: "POST",
        headers: adminHeaders(),
        body: JSON.stringify({ date: $("#clock-date").value, time: $("#clock-time").value })
      });
      await refreshClock();
      await loadSchedule();
      notify("Simulated clock updated.");
    } catch (error) {
      setMessage($("#admin-message"), error.message, true);
    }
  });

  $("#reset-demo").addEventListener("click", async () => {
    if (!window.confirm("Reset all demo accounts, bookings, attendance, and the simulated clock?")) return;
    try {
      await api("/api/admin/reset", {
        method: "POST",
        headers: adminHeaders(),
        body: JSON.stringify({ confirm: true })
      });
      await refreshClock();
      await loadSchedule();
      $("#admin-message").textContent = "Demo data reset to the original seed.";
      notify("Demo data reset.");
    } catch (error) {
      setMessage($("#admin-message"), error.message, true);
    }
  });

  dateInput.addEventListener("change", loadSchedule);
  $("#route-select").addEventListener("change", loadSchedule);
  $("#direction-select").addEventListener("change", loadSchedule);

  initialize();
})();
