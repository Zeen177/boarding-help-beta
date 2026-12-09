// Plain-assert tests for the core logic. Run: ./test_core
#include <cassert>
#include <iostream>
#include "../src/core.hpp"
using namespace core;

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::cerr << "FAIL line " << __LINE__ << ": " #c "\n"; ++fails; } } while (0)
template <class F> static bool throws_code(F f, int code) { try { f(); } catch (const ApiError& e) { return e.code == code; } return false; }

int main() {
    // --- ETA model ---
    auto all = eta::simulate(2000, 42);
    std::vector<eta::Sample> tr(all.begin(), all.begin() + 1600), te(all.begin() + 1600, all.end());
    auto m = eta::train(tr);
    auto ev = eta::evaluate(m, te);
    CHECK(ev.mae_model < ev.mae_baseline);            // beats "predict the mean"
    CHECK(ev.mae_model < 1.5);
    CHECK(ev.coverage80 > 0.7 && ev.coverage80 < 0.9);  // 80% range is roughly honest on same-distribution data
    auto shift = eta::evaluate(m, eta::simulate(500, 7, 1.6));
    CHECK(shift.mae_model > ev.mae_model);            // stress test: worse when reality differs
    CHECK(shift.coverage80 < ev.coverage80);          // and the range under-covers: this is the "AI is wrong" case
    auto a = eta::predict(m, 3, 0, 0), b = eta::predict(m, 6, 0, 0), c = eta::predict(m, 6, 1, 0);
    CHECK(b > a); CHECK(c > b);                       // more stops / peak => longer

    // --- state machine ---
    CHECK(allowed("sent", "confirmed")); CHECK(allowed("confirmed", "boarded"));
    CHECK(!allowed("boarded", "sent")); CHECK(!allowed("cancelled", "confirmed")); CHECK(!allowed("sent", "boarded"));

    // --- board ---
    Db db(":memory:");
    db.exec(kSchema);
    seed(db);
    Board bd(db, 120);

    CHECK(throws_code([&] { bd.create(1, 3, 5, 1); }, 409));   // wheelchair on NOT low-floor bus
    CHECK(throws_code([&] { bd.create(1, 99, 5, 1); }, 404));  // unknown run
    CHECK(throws_code([&] { bd.create(1, 1, 99, 1); }, 404));  // stop not on route
    Request r1 = bd.create(1, 1, 5, 1);
    CHECK(r1.status == "sent"); CHECK(r1.eta_lo <= r1.eta_mid && r1.eta_mid <= r1.eta_hi);
    CHECK(throws_code([&] { bd.create(1, 2, 5, 1); }, 409));   // one active request per rider
    auto list = bd.driver_list(1);
    CHECK(list.size() == 1 && list[0].status == "notified");
    CHECK(throws_code([&] { bd.complete(r1.id, "boarded"); }, 409));  // cannot board before driver confirms
    bd.driver_answer(r1.id, "stop");
    CHECK(bd.get(r1.id).status == "confirmed");
    bd.complete(r1.id, "boarded");
    CHECK(db.query("SELECT wheelchair_used w FROM bus_run WHERE run_id=1")[0]["w"] == "1");
    CHECK(throws_code([&] { bd.cancel(r1.id); }, 409));        // finished trips cannot be cancelled
    bd.feedback(r1.id, 4, "ok");
    CHECK(throws_code([&] { bd.feedback(r1.id, 9, ""); }, 400));

    // bus full -> moved to next low-floor run, original kept, link stored
    Request r2 = bd.create(2, 1, 6, 1);   // run 1 is now full (cap 1, used 1)
    Request moved = bd.driver_answer(r2.id, "full");
    CHECK(moved.status == "moved" && moved.moved_to != 0);
    Request& nr = bd.get(moved.moved_to);
    CHECK(nr.run == 2 && nr.moved_from == 1 && nr.status == "sent");
    // run 3 is not low-floor and run 2 is the only candidate; fill run 2 then expect declined_full
    bd.driver_answer(nr.id, "stop"); bd.complete(nr.id, "boarded");
    Request r3 = bd.create(1, 1, 7, 1);
    Request d = bd.driver_answer(r3.id, "full");
    CHECK(d.status == "declined_full");

    // bus passed the stop
    for (int i = 0; i < 6; ++i) bd.advance(1);
    CHECK(throws_code([&] { bd.create(1, 1, 5, 1); }, 409));

    // analytics shape
    auto an = bd.analytics();
    CHECK(an["descriptive"]["requests_total"].get<long>() >= 4);
    CHECK(an.contains("diagnostic") && an.contains("predictive") && an.contains("prescriptive"));

    // timeout -> unanswered
    Board fast(db, -1);
    fast.reset();
    Request r4 = fast.create(1, 1, 5, 1);
    CHECK(fast.get(r4.id).status == "unanswered");

    std::cout << (fails ? "FAILED\n" : "ALL TESTS PASSED\n");
    return fails ? 1 : 0;
}
