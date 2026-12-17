// Parity test: target stickiness.
//
// The scripted sequence in the fixture is a story, not a sample: acquire, hold, a closer
// distraction, switch away, lose the target, sit through the grace window, reacquire, then
// two equally good boxes. Any drift in the switch ratio, the match gate or the grace count
// changes the chosen-index line.

#include "check.h"
#include "parity/fixture_io.h"
#include "payload/detect/postprocess.h"
#include "payload/detect/track.h"

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

namespace {
using nlohmann::json;
using clarity::fixture::load_text;
using clarity::payload::detect::Detection;

std::vector<Detection> to_dets(const json& arr) {
    std::vector<Detection> out;
    for (const auto& row : arr) {
        Detection d;
        d.x1 = row.at(0).get<double>();
        d.y1 = row.at(1).get<double>();
        d.x2 = row.at(2).get<double>();
        d.y2 = row.at(3).get<double>();
        d.conf = row.at(4).get<double>();
        d.cls = row.at(5).get<int>();
        out.push_back(d);
    }
    return out;
}

void run_fixture(const char* name) {
    using namespace clarity::payload::detect;

    const auto f = json::parse(load_text(name));
    const double cx = f.at("cx").get<double>();
    const double cy = f.at("cy").get<double>();

    TargetTracker tracker(f.at("match_iou").get<double>(), f.at("switch_ratio").get<double>(),
                          f.at("grace_frames").get<int>());

    const auto& steps = f.at("steps");
    const auto& chosen = f.at("chosen");
    const auto& switched = f.at("switched");
    CHECK_EQ(steps.size(), chosen.size());

    for (std::size_t i = 0; i < steps.size(); ++i) {
        const std::string note = steps[i].at(1).get<std::string>();
        const auto dets = to_dets(steps[i].at(0));

        const auto got = tracker.select(dets, cx, cy);
        const int got_idx = got ? static_cast<int>(*got) : -1;
        const int want_idx = chosen[i].get<int>();

        CHECK_MSG(got_idx == want_idx,
                  std::string(name) + " step " + std::to_string(i) + " (" + note +
                      "): chose " + std::to_string(got_idx) + " want " +
                      std::to_string(want_idx));
        CHECK_MSG(tracker.switched() == switched[i].get<bool>(),
                  std::string(name) + " step " + std::to_string(i) + " (" + note +
                      "): switched flag differs");
    }

    // reset must clear everything
    tracker.select({}, cx, cy);
    tracker.reset();
    CHECK_EQ(tracker.missed_frames(), 0);
    CHECK_EQ(tracker.switched(), false);
}

}  // namespace

int run();

int main() {
    clarity::check::setup();
    return clarity::check::guard(run);
}

int run() {
    run_fixture("tracker_default");
    run_fixture("tracker_eager");

    // a box that drifts past the match gate stops being the continuation
    {
        using namespace clarity::payload::detect;
        TargetTracker tracker;                       // 0.30 iou, 0.55 ratio, 5 grace
        std::vector<Detection> far{{500, 500, 540, 600, 0.9, 0}};
        CHECK(tracker.select(far, 200, 200).has_value());
        std::vector<Detection> moved{{100, 100, 140, 200, 0.9, 0}};
        const auto next = tracker.select(moved, 200, 200);
        CHECK(next.has_value());
        CHECK_EQ(static_cast<int>(*next), 0);
        // no previous box matched, so this counts as a switch
        CHECK(tracker.switched());
    }

    // grace window: exactly grace_frames misses clears the previous box
    {
        using namespace clarity::payload::detect;
        TargetTracker t(0.30, 0.55, 2);
        std::vector<Detection> one{{190, 100, 230, 300, 0.9, 0}};
        CHECK(t.select(one, 200, 200).has_value());
        std::vector<Detection> empty;
        CHECK(!t.select(empty, 200, 200).has_value());
        CHECK_EQ(t.missed_frames(), 1);
        CHECK(!t.select(empty, 200, 200).has_value());
        CHECK_EQ(t.missed_frames(), 2);            // >= grace -> cleared
        CHECK(!t.switched());
        // a later detection is now a fresh acquisition, not a continuation
        CHECK(t.select(one, 200, 200).has_value());
        CHECK(!t.switched());
    }

    return clarity::check::finish("tracker_parity");
}
