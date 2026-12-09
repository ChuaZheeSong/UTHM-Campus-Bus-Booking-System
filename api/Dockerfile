FROM debian:bookworm-slim AS build

RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates cmake g++ libsqlite3-dev libssl-dev make \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY . .
RUN cmake -S api -B build -DCMAKE_BUILD_TYPE=Release \
    && cmake --build build --parallel

FROM debian:bookworm-slim

RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates libsqlite3-0 libssl3 \
    && rm -rf /var/lib/apt/lists/* \
    && mkdir -p /data

WORKDIR /app
COPY --from=build /src/build/uthm_bus_api /app/uthm_bus_api
ENV PORT=8080
ENV BUS_DATA_DIR=/data
VOLUME ["/data"]
EXPOSE 8080
CMD ["/app/uthm_bus_api"]
