// core.hpp - data layer + request board (no HTTP here, so it can be unit-tested).
// Course mapping (Lesson 22): unordered_map = O(1) lookup by request_id,
// vector = list returned to the driver, std::stable_sort = driver list by requested time (ties keep arrival order).
// Data model (13-table design, 10 tables implemented in this beta):
//   stop, route, route_stop (M:N), bus, bus_run, rider, mobility_aid,
//   boarding_request, request_event, feedback.
// ALL DATA IS SIMULATED DEMO DATA. No real personal data, no keys, no passwords.
#pragma once
#include <sqlite3.h>

#include <algorithm>
#include <ctime>
#include <deque>
#include <map>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "eta.hpp"
#include "../third_party/json.hpp"

using json = nlohmann::json;

namespace core {

inline long now_s() { return (long)std::time(nullptr); }

// ---------- tiny sqlite wrapper ----------
class Db {
public:
    explicit Db(const std::string& path) {
        if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) throw std::runtime_error("open db");
        exec("PRAGMA foreign_keys=ON;");
    }
    ~Db() { sqlite3_close(db_); }
    Db(const Db&) = delete;
    Db& operator=(const Db&) = delete;

    void exec(const std::string& sql) {
        char* err = nullptr;
        if (sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &err) != SQLITE_OK) {
            std::string m = err ? err : "sql error";
            sqlite3_free(err);
            throw std::runtime_error(m + " :: " + sql);
        }
    }
    // Run a statement with bound params; returns rows as vector of string-maps.
    using Row = std::map<std::string, std::string>;
    std::vector<Row> query(const std::string& sql, const std::vector<std::string>& p = {}) {
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &st, nullptr) != SQLITE_OK)
            throw std::runtime_error(std::string(sqlite3_errmsg(db_)) + " :: " + sql);
        for (size_t i = 0; i < p.size(); ++i)
            sqlite3_bind_text(st, (int)i + 1, p[i].c_str(), -1, SQLITE_TRANSIENT);
        std::vector<Row> out;
        int rc;
        while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
            Row r;
            for (int c = 0; c < sqlite3_column_count(st); ++c) {
                const unsigned char* t = sqlite3_column_text(st, c);
                r[sqlite3_column_name(st, c)] = t ? (const char*)t : "";
            }
            out.push_back(std::move(r));
        }
        sqlite3_finalize(st);
        if (rc != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db_));
        return out;
    }
    long insert(const std::string& sql, const std::vector<std::string>& p) {
        query(sql, p);
        return (long)sqlite3_last_insert_rowid(db_);
    }
private:
    sqlite3* db_ = nullptr;
};

inline const char* kSchema = R"SQL(
CREATE TABLE IF NOT EXISTS stop(stop_id INTEGER PRIMARY KEY, name TEXT NOT NULL, accessible INTEGER NOT NULL DEFAULT 1);
CREATE TABLE IF NOT EXISTS route(route_id INTEGER PRIMARY KEY, number TEXT NOT NULL);
CREATE TABLE IF NOT EXISTS route_stop(route_id INTEGER NOT NULL REFERENCES route, stop_id INTEGER NOT NULL REFERENCES stop,
  seq INTEGER NOT NULL, PRIMARY KEY(route_id, stop_id));
CREATE TABLE IF NOT EXISTS bus(bus_id INTEGER PRIMARY KEY, label TEXT NOT NULL, low_floor INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS bus_run(run_id INTEGER PRIMARY KEY, route_id INTEGER NOT NULL REFERENCES route,
  bus_id INTEGER NOT NULL REFERENCES bus, position_seq INTEGER NOT NULL DEFAULT 0,
  wheelchair_cap INTEGER NOT NULL DEFAULT 1, wheelchair_used INTEGER NOT NULL DEFAULT 0,
  peak INTEGER NOT NULL DEFAULT 0, rain INTEGER NOT NULL DEFAULT 0);
CREATE TABLE IF NOT EXISTS rider(rider_id INTEGER PRIMARY KEY, display_name TEXT NOT NULL);
CREATE TABLE IF NOT EXISTS mobility_aid(aid_id INTEGER PRIMARY KEY, name TEXT NOT NULL, needs_ramp INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS boarding_request(request_id INTEGER PRIMARY KEY, rider_id INTEGER NOT NULL REFERENCES rider,
  run_id INTEGER NOT NULL REFERENCES bus_run, stop_id INTEGER NOT NULL REFERENCES stop,
  aid_id INTEGER NOT NULL REFERENCES mobility_aid, status TEXT NOT NULL, requested_at INTEGER NOT NULL,
  answered_at INTEGER, moved_from_run_id INTEGER REFERENCES bus_run, moved_to_request_id INTEGER,
  eta_mid REAL, eta_lo REAL, eta_hi REAL);
CREATE TABLE IF NOT EXISTS request_event(event_id INTEGER PRIMARY KEY, request_id INTEGER NOT NULL REFERENCES boarding_request,
  at INTEGER NOT NULL, actor TEXT NOT NULL, event_type TEXT NOT NULL, detail TEXT);
CREATE TABLE IF NOT EXISTS feedback(request_id INTEGER PRIMARY KEY REFERENCES boarding_request, rating INTEGER NOT NULL, comment TEXT);
)SQL";

// Demo data. Names are clearly fake. 3 stops, 1 route, 3 runs (one bus is not low-floor).
inline void seed(Db& db) {
    db.exec("DELETE FROM feedback; DELETE FROM request_event; DELETE FROM boarding_request; DELETE FROM bus_run;"
            "DELETE FROM bus; DELETE FROM route_stop; DELETE FROM route; DELETE FROM stop; DELETE FROM rider;"
            "DELETE FROM mobility_aid;");
    db.exec("INSERT INTO stop VALUES(1,'Demo Stop A',1),(2,'Demo Stop B',1),(3,'Demo Stop C',1),(4,'Demo Stop D',1),"
            "(5,'Demo Stop E',1),(6,'Demo Stop F',1),(7,'Demo Stop G',1),(8,'Demo Stop H',0);"
            "INSERT INTO route VALUES(1,'D-100');"
            "INSERT INTO route_stop VALUES(1,1,1),(1,2,2),(1,3,3),(1,4,4),(1,5,5),(1,6,6),(1,7,7),(1,8,8);"
            "INSERT INTO bus VALUES(1,'Demo bus 100 (low-floor)',1),(2,'Demo bus 220 (low-floor)',1),(3,'Demo bus 7 (NOT low-floor)',0);"
            "INSERT INTO bus_run(run_id,route_id,bus_id,position_seq,peak,rain) VALUES(1,1,1,0,1,0),(2,1,2,0,1,0),(3,1,3,0,1,0);"
            "INSERT INTO rider VALUES(1,'Demo Rider 1'),(2,'Demo Rider 2');"
            "INSERT INTO mobility_aid VALUES(1,'Manual wheelchair',1),(2,'Electric wheelchair',1),(3,'Walker',0),(4,'Cane',0);");
}

// ---------- request board ----------
struct Request {
    long id = 0, rider = 0, run = 0, stop = 0, aid = 0;
    std::string status;
    long requested_at = 0, answered_at = 0, moved_from = 0, moved_to = 0;
    double eta_mid = 0, eta_lo = 0, eta_hi = 0;
};

inline json to_json(const Request& r) {
    return {{"request_id", r.id}, {"rider_id", r.rider}, {"run_id", r.run}, {"stop_id", r.stop}, {"aid_id", r.aid},
            {"status", r.status}, {"requested_at", r.requested_at}, {"answered_at", r.answered_at},
            {"moved_from_run_id", r.moved_from}, {"moved_to_request_id", r.moved_to},
            {"eta_min", r.eta_mid}, {"eta_lo", r.eta_lo}, {"eta_hi", r.eta_hi}};
}

struct ApiError : std::runtime_error {
    int code;
    ApiError(int c, const std::string& m) : std::runtime_error(m), code(c) {}
};

// Allowed status transitions. Anything else is rejected (409).
inline bool allowed(const std::string& from, const std::string& to) {
    static const std::multimap<std::string, std::string> t = {
        {"sent", "notified"}, {"sent", "confirmed"}, {"sent", "moved"}, {"sent", "declined_full"},
        {"sent", "cancelled"}, {"sent", "unanswered"}, {"sent", "missed"},
        {"notified", "confirmed"}, {"notified", "moved"}, {"notified", "declined_full"},
        {"notified", "cancelled"}, {"notified", "unanswered"}, {"notified", "missed"},
        {"confirmed", "boarded"}, {"confirmed", "missed"}, {"confirmed", "cancelled"}};
    auto range = t.equal_range(from);
    for (auto it = range.first; it != range.second; ++it)
        if (it->second == to) return true;
    return false;
}

class Board {
public:
    Board(Db& db, long answer_timeout_s = 120) : db_(db), timeout_(answer_timeout_s) { eta_init(); reload(); }

    // ---- ETA model (trained once at start on simulated data; fixed seed) ----
    void eta_init() {
        auto all = eta::simulate(2000, 42);
        size_t cut = all.size() * 8 / 10;
        std::vector<eta::Sample> tr(all.begin(), all.begin() + cut), te(all.begin() + cut, all.end());
        model_ = eta::train(tr);
        ev_test_ = eta::evaluate(model_, te);
        ev_shift_ = eta::evaluate(model_, eta::simulate(500, 7, 1.6));  // reality slower than assumed
    }
    json model_info() const {
        return {{"data", "SIMULATED (formula + noise). Shows the pipeline works, not real bus behaviour."},
                {"features", {"stops_remaining", "peak", "rain", "stops_remaining*peak"}},
                {"weights", model_.w}, {"train_sigma_min", model_.sigma},
                {"test", {{"n", ev_test_.n}, {"mae_model_min", ev_test_.mae_model},
                          {"mae_baseline_mean_min", ev_test_.mae_baseline}, {"range80_coverage", ev_test_.coverage80}}},
                {"stress_test_peak_slower_than_assumed",
                 {{"n", ev_shift_.n}, {"mae_model_min", ev_shift_.mae_model},
                  {"mae_baseline_mean_min", ev_shift_.mae_baseline}, {"range80_coverage", ev_shift_.coverage80}}},
                {"usage_rule", "Reference only. Driver confirmation always takes priority."}};
    }

    void reload() {
        by_id_.clear();
        for (auto& r : db_.query("SELECT * FROM boarding_request ORDER BY request_id")) {
            Request q = from_row(r);
            by_id_[q.id] = q;
        }
    }

    long stop_seq(long route, long stop) {
        auto r = db_.query("SELECT seq FROM route_stop WHERE route_id=? AND stop_id=?",
                           {std::to_string(route), std::to_string(stop)});
        if (r.empty()) throw ApiError(404, "stop not on route");
        return std::stol(r[0]["seq"]);
    }

    json estimate(long run, long stop) {
        auto r = db_.query("SELECT route_id,position_seq,peak,rain FROM bus_run WHERE run_id=?", {std::to_string(run)});
        if (r.empty()) throw ApiError(404, "run not found");
        long seq = stop_seq(std::stol(r[0]["route_id"]), stop);
        long pos = std::stol(r[0]["position_seq"]);
        long n = seq - pos;
        if (n <= 0) return {{"passed", true}};
        auto g = eta::predict_range(model_, (double)n, std::stod(r[0]["peak"]), std::stod(r[0]["rain"]));
        return {{"passed", false}, {"stops_away", n}, {"eta_min", g.mid}, {"eta_lo", g.lo}, {"eta_hi", g.hi},
                {"label", "Simulated-data estimate. Not a promise. Watch for the bus and tell the driver."}};
    }

    // Create a request (status "sent"). Validates low-floor / accessibility honestly.
    Request create(long rider, long run, long stop, long aid) {
        auto rr = db_.query("SELECT r.route_id, r.position_seq, b.low_floor FROM bus_run r JOIN bus b USING(bus_id) WHERE run_id=?",
                            {std::to_string(run)});
        if (rr.empty()) throw ApiError(404, "run not found");
        if (db_.query("SELECT 1 FROM rider WHERE rider_id=?", {std::to_string(rider)}).empty()) throw ApiError(404, "rider not found");
        auto ar = db_.query("SELECT needs_ramp FROM mobility_aid WHERE aid_id=?", {std::to_string(aid)});
        if (ar.empty()) throw ApiError(404, "aid not found");
        long seq = stop_seq(std::stol(rr[0]["route_id"]), stop);
        if (seq <= std::stol(rr[0]["position_seq"])) throw ApiError(409, "bus already passed this stop");
        if (ar[0]["needs_ramp"] == "1" && rr[0]["low_floor"] != "1") throw ApiError(409, "this bus has no ramp (not low-floor)");
        for (auto& kv : by_id_)  // one live request per rider
            if (kv.second.rider == rider && (kv.second.status == "sent" || kv.second.status == "notified" || kv.second.status == "confirmed"))
                throw ApiError(409, "rider already has an active request");
        Request q;
        q.rider = rider; q.run = run; q.stop = stop; q.aid = aid; q.status = "sent"; q.requested_at = now_s();
        auto e = estimate(run, stop);
        if (!e["passed"].get<bool>()) { q.eta_mid = e["eta_min"]; q.eta_lo = e["eta_lo"]; q.eta_hi = e["eta_hi"]; }
        q.id = db_.insert("INSERT INTO boarding_request(rider_id,run_id,stop_id,aid_id,status,requested_at,eta_mid,eta_lo,eta_hi) VALUES(?,?,?,?,?,?,?,?,?)",
                          {std::to_string(rider), std::to_string(run), std::to_string(stop), std::to_string(aid), "sent",
                           std::to_string(q.requested_at), std::to_string(q.eta_mid), std::to_string(q.eta_lo), std::to_string(q.eta_hi)});
        by_id_[q.id] = q;
        log(q.id, "rider", "request_sent", "");
        return q;
    }

    Request& get(long id) {
        auto it = by_id_.find(id);  // O(1)
        if (it == by_id_.end()) throw ApiError(404, "request not found");
        expire_if_needed(it->second);
        return it->second;
    }

    // Driver's list for a run: oldest first, stable. Marks "sent" as "notified" (delivered to the driver screen).
    std::vector<Request> driver_list(long run) {
        std::vector<Request> v;
        for (auto& kv : by_id_) {
            if (kv.second.run != run) continue;
            expire_if_needed(kv.second);
            if (kv.second.status == "sent") set_status(kv.second, "notified", "driver", "delivered_to_driver", "");
            v.push_back(kv.second);
        }
        std::stable_sort(v.begin(), v.end(), [](const Request& a, const Request& b) {
            if (a.requested_at != b.requested_at) return a.requested_at < b.requested_at;
            return a.id < b.id;
        });
        return v;
    }

    // Driver answer: "stop" (will stop) or "full" (wheelchair space full -> move to next suitable run).
    Request driver_answer(long id, const std::string& action) {
        Request& q = get(id);
        if (action == "stop") {
            transition(q, "confirmed", "driver", "driver_confirmed", "");
            q.answered_at = now_s();
            db_.query("UPDATE boarding_request SET answered_at=? WHERE request_id=?", {std::to_string(q.answered_at), std::to_string(q.id)});
            return q;
        }
        if (action != "full") throw ApiError(400, "action must be stop or full");
        long next = find_next_run(q);
        q.answered_at = now_s();
        db_.query("UPDATE boarding_request SET answered_at=? WHERE request_id=?", {std::to_string(q.answered_at), std::to_string(q.id)});
        if (next == 0) {
            transition(q, "declined_full", "driver", "bus_full_no_next_run", "");
            return q;
        }
        transition(q, "moved", "driver", "bus_full_moved", "to_run=" + std::to_string(next));
        long old_id = q.id, rider = q.rider, stop = q.stop, aid = q.aid, from = q.run;
        by_id_[old_id].status = "moved";  // so the one-active-request rule does not block the move
        Request n = create_moved(rider, next, stop, aid, from);
        by_id_[old_id].moved_to = n.id;
        db_.query("UPDATE boarding_request SET moved_to_request_id=? WHERE request_id=?", {std::to_string(n.id), std::to_string(old_id)});
        return by_id_[old_id];
    }

    Request complete(long id, const std::string& outcome) {
        Request& q = get(id);
        if (outcome != "boarded" && outcome != "missed") throw ApiError(400, "outcome must be boarded or missed");
        transition(q, outcome, "driver", outcome, "");
        if (outcome == "boarded") {
            auto a = db_.query("SELECT needs_ramp FROM mobility_aid WHERE aid_id=?", {std::to_string(q.aid)});
            if (!a.empty() && a[0]["needs_ramp"] == "1")
                db_.query("UPDATE bus_run SET wheelchair_used=wheelchair_used+1 WHERE run_id=?", {std::to_string(q.run)});
        }
        return q;
    }

    Request cancel(long id) {
        Request& q = get(id);
        transition(q, "cancelled", "rider", "rider_cancelled", "");
        return q;
    }

    void feedback(long id, int rating, const std::string& comment) {
        Request& q = get(id);
        if (q.status != "boarded" && q.status != "missed" && q.status != "cancelled") throw ApiError(409, "finish the trip first");
        if (rating < 1 || rating > 5) throw ApiError(400, "rating 1-5");
        db_.query("INSERT OR REPLACE INTO feedback(request_id,rating,comment) VALUES(?,?,?)",
                  {std::to_string(id), std::to_string(rating), comment.substr(0, 300)});
        log(id, "rider", "feedback", "rating=" + std::to_string(rating));
    }

    // Simulation controls (moderator): advance a bus one stop; set peak/rain scenario.
    void advance(long run) {
        db_.query("UPDATE bus_run SET position_seq=position_seq+1 WHERE run_id=?", {std::to_string(run)});
        auto rr = db_.query("SELECT route_id,position_seq FROM bus_run WHERE run_id=?", {std::to_string(run)});
        if (rr.empty()) throw ApiError(404, "run not found");
        const long route = std::stol(rr[0]["route_id"]);
        const long position = std::stol(rr[0]["position_seq"]);
        for (auto& kv : by_id_) {
            Request& q = kv.second;
            if (q.run != run) continue;
            const long target = stop_seq(route, q.stop);
            if ((q.status == "sent" || q.status == "notified" || q.status == "confirmed") && target < position) {
                transition(q, "missed", "system", "bus_passed_boarding_stop",
                           "position_seq=" + std::to_string(position));
            } else if (q.status == "confirmed" && target == position) {
                log(q.id, "system", "bus_arrived_at_stop", "");
            }
        }
    }
    void scenario(long run, int peak, int rain) {
        db_.query("UPDATE bus_run SET peak=?, rain=? WHERE run_id=?", {std::to_string(peak ? 1 : 0), std::to_string(rain ? 1 : 0), std::to_string(run)});
    }

    // ---- Lesson 23: descriptive + diagnostic + predictive/prescriptive summary ----
    json analytics() {
        json a;
        auto cnt = db_.query("SELECT status, COUNT(*) c FROM boarding_request GROUP BY status ORDER BY status");
        json by = json::object();
        long total = 0;
        for (auto& r : cnt) { by[r["status"]] = std::stol(r["c"]); total += std::stol(r["c"]); }
        a["descriptive"] = {{"requests_total", total}, {"by_status", by}};
        auto avg = db_.query("SELECT AVG(answered_at-requested_at) s, COUNT(answered_at) n FROM boarding_request WHERE answered_at IS NOT NULL");
        a["descriptive"]["avg_driver_answer_seconds"] = avg[0]["n"] == "0" ? json(nullptr) : json(std::stod(avg[0]["s"]));
        auto fb = db_.query("SELECT AVG(rating) r, COUNT(*) n FROM feedback");
        a["descriptive"]["feedback_n"] = std::stol(fb[0]["n"]);
        a["descriptive"]["feedback_avg"] = fb[0]["n"] == "0" ? json(nullptr) : json(std::stod(fb[0]["r"]));
        long missed = by.value("missed", 0L), unans = by.value("unanswered", 0L), declined = by.value("declined_full", 0L),
             moved = by.value("moved", 0L);
        a["diagnostic"] = {{"missed", missed}, {"driver_never_answered", unans}, {"bus_full_no_next_run", declined}, {"moved_to_next_bus", moved},
                           {"note", "Why a boarding did not happen: driver silence, full bus, or the bus left."}};
        auto err = db_.query("SELECT AVG(ABS((b.answered_at - b.requested_at)/60.0 - b.eta_mid)) e, COUNT(*) n FROM boarding_request b WHERE b.status='boarded' AND b.answered_at IS NOT NULL");
        a["predictive"] = {{"model", model_info()},
                           {"note", "Demo requests resolve in seconds, so live prediction error is not meaningful here; see model.test and stress_test."}};
        (void)err;
        a["prescriptive"] = {{"rules", {"Bus full -> move to next low-floor run with space (moved_from_run_id kept)",
                                        "No driver answer in timeout -> tell rider to signal the driver and consider the next bus",
                                        "Rider sees an ETA range, never a single promised minute"}}};
        return a;
    }

    json events(long request_id) {
        json out = json::array();
        for (auto& r : db_.query("SELECT at,actor,event_type,detail FROM request_event WHERE request_id=? ORDER BY event_id", {std::to_string(request_id)}))
            out.push_back({{"at", std::stol(r["at"])}, {"actor", r["actor"]}, {"event", r["event_type"]}, {"detail", r["detail"]}});
        return out;
    }

    void reset() { seed(db_); reload(); }
    Db& db() { return db_; }

private:
    Db& db_;
    long timeout_;
    eta::Model model_;
    eta::Eval ev_test_{}, ev_shift_{};
    std::unordered_map<long, Request> by_id_;

    static Request from_row(Db::Row& r) {
        Request q;
        q.id = std::stol(r["request_id"]); q.rider = std::stol(r["rider_id"]); q.run = std::stol(r["run_id"]);
        q.stop = std::stol(r["stop_id"]); q.aid = std::stol(r["aid_id"]); q.status = r["status"];
        q.requested_at = std::stol(r["requested_at"]);
        q.answered_at = r["answered_at"].empty() ? 0 : std::stol(r["answered_at"]);
        q.moved_from = r["moved_from_run_id"].empty() ? 0 : std::stol(r["moved_from_run_id"]);
        q.moved_to = r["moved_to_request_id"].empty() ? 0 : std::stol(r["moved_to_request_id"]);
        q.eta_mid = r["eta_mid"].empty() ? 0 : std::stod(r["eta_mid"]);
        q.eta_lo = r["eta_lo"].empty() ? 0 : std::stod(r["eta_lo"]);
        q.eta_hi = r["eta_hi"].empty() ? 0 : std::stod(r["eta_hi"]);
        return q;
    }

    void log(long id, const std::string& actor, const std::string& ev, const std::string& detail) {
        db_.query("INSERT INTO request_event(request_id,at,actor,event_type,detail) VALUES(?,?,?,?,?)",
                  {std::to_string(id), std::to_string(now_s()), actor, ev, detail});
    }
    void set_status(Request& q, const std::string& to, const std::string& actor, const std::string& ev, const std::string& d) {
        q.status = to;
        db_.query("UPDATE boarding_request SET status=? WHERE request_id=?", {to, std::to_string(q.id)});
        log(q.id, actor, ev, d);
    }
    void transition(Request& q, const std::string& to, const std::string& actor, const std::string& ev, const std::string& d) {
        if (!allowed(q.status, to)) throw ApiError(409, "cannot go from " + q.status + " to " + to);
        set_status(q, to, actor, ev, d);
    }
    void expire_if_needed(Request& q) {
        if ((q.status == "sent" || q.status == "notified") && now_s() - q.requested_at > timeout_)
            set_status(q, "unanswered", "system", "driver_no_answer_timeout", "");
    }
    // Next run on the same route that is still before the rider's stop, low-floor, with wheelchair space.
    long find_next_run(const Request& q) {
        auto cur = db_.query("SELECT route_id FROM bus_run WHERE run_id=?", {std::to_string(q.run)});
        long route = std::stol(cur[0]["route_id"]);
        long seq = stop_seq(route, q.stop);
        auto cand = db_.query("SELECT r.run_id FROM bus_run r JOIN bus b USING(bus_id) WHERE r.route_id=? AND r.run_id<>? "
                              "AND b.low_floor=1 AND r.wheelchair_used<r.wheelchair_cap AND r.position_seq<? ORDER BY r.run_id",
                              {std::to_string(route), std::to_string(q.run), std::to_string(seq)});
        return cand.empty() ? 0 : std::stol(cand[0]["run_id"]);
    }
    Request create_moved(long rider, long run, long stop, long aid, long from) {
        Request q;
        q.rider = rider; q.run = run; q.stop = stop; q.aid = aid; q.status = "sent"; q.requested_at = now_s(); q.moved_from = from;
        auto e = estimate(run, stop);
        if (!e["passed"].get<bool>()) { q.eta_mid = e["eta_min"]; q.eta_lo = e["eta_lo"]; q.eta_hi = e["eta_hi"]; }
        q.id = db_.insert("INSERT INTO boarding_request(rider_id,run_id,stop_id,aid_id,status,requested_at,moved_from_run_id,eta_mid,eta_lo,eta_hi) VALUES(?,?,?,?,?,?,?,?,?,?)",
                          {std::to_string(rider), std::to_string(run), std::to_string(stop), std::to_string(aid), "sent",
                           std::to_string(q.requested_at), std::to_string(from), std::to_string(q.eta_mid), std::to_string(q.eta_lo), std::to_string(q.eta_hi)});
        by_id_[q.id] = q;
        log(q.id, "system", "request_moved_from_full_bus", "from_run=" + std::to_string(from));
        return q;
    }
};

}  // namespace core

