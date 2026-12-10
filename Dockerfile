FROM ubuntu:24.04 AS build
RUN apt-get update && apt-get install -y g++ cmake libsqlite3-dev && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY . .
RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j2 && ./build/test_core
FROM ubuntu:24.04
RUN apt-get update && apt-get install -y libsqlite3-0 && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY --from=build /app/build/server /app/server
COPY web /app/web
ENV WEB_DIR=/app/web DB_PATH=/app/demo.db
CMD ["./server"]
