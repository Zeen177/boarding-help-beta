// main.cpp - HTTP API + static files. Run: ./server  (env PORT, DB_PATH, WEB_DIR)
// All data is simulated demo data. No keys or real personal data.
#include <cstdlib>
#include <iostream>
#include <mutex>

#include "../third_party/httplib.h"
#include "core.hpp"

using namespace core;

static std::string env(const char* k, const char* d) { const char* v = std::getenv(k); return v ? v : d; }

int main() {
    Db db(env("DB_PATH", "demo.db"));
    db.exec(kSchema);
    if (db.query("SELECT COUNT(*) c FROM stop")[0]["c"] == "0") seed(db);
    Board board(db, std::stol(env("ANSWER_TIMEOUT_S", "120")));
    std::mutex mu;
    httplib::Server svr;
    svr.set_mount_point("/", env("WEB_DIR", "web"));

    // Wrap a handler: lock, run, map errors to JSON.
    auto h = [&](std::function<json(const httplib::Request&)> f) {
        return [&, f](const httplib::Request& req, httplib::Response& res) {
            std::lock_guard<std::mutex> lk(mu);
            try { res.set_content(f(req).dump(), "application/json"); }
            catch (const ApiError& e) { res.status = e.code; res.set_content(json{{"error", e.what()}}.dump(), "application/json"); }
            catch (const json::exception& e) { res.status = 400; res.set_content(json{{"error", "bad json"}}.dump(), "application/json"); }
            catch (const std::invalid_argument&) { res.status = 400; res.set_content(json{{"error", "bad number"}}.dump(), "application/json"); }
            catch (const std::exception& e) { res.status = 500; res.set_content(json{{"error", "server error"}}.dump(), "application/json"); }
        };
    };
    auto id = [](const httplib::Request& r) { return std::stol(r.matches[1].str()); };
    auto body = [](const httplib::Request& r) { return json::parse(r.body.empty() ? "{}" : r.body); };

    svr.Get("/api/health", h([&](auto&) { return json{{"ok", true}, {"data", "SIMULATED DEMO DATA"}}; }));
    svr.Get("/api/setup", h([&](auto&) {
        json j;
        for (auto& r : db.query("SELECT stop_id,name FROM stop")) j["stops"].push_back({{"stop_id", std::stol(r["stop_id"])}, {"name", r["name"]}});
        for (auto& r : db.query("SELECT run_id,r.position_seq,r.peak,r.rain,r.wheelchair_cap,r.wheelchair_used,b.label,b.low_floor FROM bus_run r JOIN bus b USING(bus_id)"))
            j["runs"].push_back({{"run_id", std::stol(r["run_id"])}, {"label", r["label"]}, {"low_floor", r["low_floor"] == "1"},
                                 {"position_seq", std::stol(r["position_seq"])}, {"peak", r["peak"] == "1"}, {"rain", r["rain"] == "1"},
                                 {"wheelchair_cap", std::stol(r["wheelchair_cap"])}, {"wheelchair_used", std::stol(r["wheelchair_used"])}});
        for (auto& r : db.query("SELECT aid_id,name FROM mobility_aid")) j["aids"].push_back({{"aid_id", std::stol(r["aid_id"])}, {"name", r["name"]}});
        for (auto& r : db.query("SELECT rider_id,display_name FROM rider")) j["riders"].push_back({{"rider_id", std::stol(r["rider_id"])}, {"name", r["display_name"]}});
        return j;
    }));
    svr.Get("/api/estimate", h([&](const httplib::Request& r) {
        return board.estimate(std::stol(r.get_param_value("run_id")), std::stol(r.get_param_value("stop_id")));
    }));
    svr.Get("/api/model", h([&](auto&) { return board.model_info(); }));
    svr.Post("/api/requests", h([&](const httplib::Request& r) {
        json b = body(r);
        return to_json(board.create(b.at("rider_id"), b.at("run_id"), b.at("stop_id"), b.at("aid_id")));
    }));
    svr.Get(R"(/api/requests/(\d+))", h([&](const httplib::Request& r) {
        json j = to_json(board.get(id(r)));
        j["events"] = board.events(id(r));
        return j;
    }));
    svr.Post(R"(/api/requests/(\d+)/cancel)", h([&](const httplib::Request& r) { return to_json(board.cancel(id(r))); }));
    svr.Post(R"(/api/requests/(\d+)/driver)", h([&](const httplib::Request& r) {
        return to_json(board.driver_answer(id(r), body(r).at("action").get<std::string>()));
    }));
    svr.Post(R"(/api/requests/(\d+)/complete)", h([&](const httplib::Request& r) {
        return to_json(board.complete(id(r), body(r).at("outcome").get<std::string>()));
    }));
    svr.Post(R"(/api/requests/(\d+)/feedback)", h([&](const httplib::Request& r) {
        json b = body(r);
        board.feedback(id(r), b.at("rating"), b.value("comment", ""));
        return json{{"ok", true}};
    }));
    svr.Get(R"(/api/driver/runs/(\d+)/requests)", h([&](const httplib::Request& r) {
        json out = json::array();
        for (auto& q : board.driver_list(id(r))) out.push_back(to_json(q));
        return out;
    }));
    svr.Post(R"(/api/sim/runs/(\d+)/advance)", h([&](const httplib::Request& r) { board.advance(id(r)); return json{{"ok", true}}; }));
    svr.Post(R"(/api/sim/runs/(\d+)/scenario)", h([&](const httplib::Request& r) {
        json b = body(r);
        board.scenario(id(r), b.value("peak", 0), b.value("rain", 0));
        return json{{"ok", true}};
    }));
    svr.Post("/api/admin/reset", h([&](auto&) { board.reset(); return json{{"ok", true}}; }));
    svr.Get("/api/analytics", h([&](auto&) { return board.analytics(); }));

    int port = std::stoi(env("PORT", "8080"));
    std::cout << "Listening on 0.0.0.0:" << port << " (simulated demo data)\n";
    svr.listen("0.0.0.0", port);
}
