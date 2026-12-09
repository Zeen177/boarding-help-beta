# Boarding Help (beta) - DA200-2 Demo Day

Rush-hour accessible bus boarding request. The driver learns that a rider is waiting BEFORE the bus arrives.
**All data is simulated demo data.** No real personal data, API keys or passwords are in this repo.

## Run locally (Linux/macOS/WSL)
    sudo apt install g++ cmake libsqlite3-dev      # macOS: brew install cmake sqlite
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
    ./build/test_core                              # unit tests
    PORT=8080 ./build/server                       # then open http://localhost:8080

## Deploy (Docker host, e.g. Render / Railway / Fly.io)
Use the Dockerfile. Set no secrets. The host provides PORT. SQLite file resets on redeploy (fine for a demo).

## Pages
- `/rider.html` rider (phone) - `/driver.html` driver (second device) - `/ops.html` operator analytics + simulation controls.

## Where things are
- `src/core.hpp`  data layer (SQLite), request board, state machine, analytics
- `src/eta.hpp`   ETA linear regression on SIMULATED data (train/test split, baseline, stress test)
- `src/main.cpp`  HTTP API (cpp-httplib) + static files
- `tests/`        `test_core.cpp` (logic), `e2e.js` (browser walk-through, needs Playwright)
- `third_party/`  cpp-httplib (MIT), nlohmann/json (MIT), unchanged single headers

## Limits (be honest)
- ETA model is trained on data produced by a formula. It proves the pipeline, not real bus behaviour.
- No real bus feed, no authentication, one SQLite file, in-process lock. Throwaway prototype, not production.
- AI assistance: see the AI-use note in the slides (fill in before submitting).
