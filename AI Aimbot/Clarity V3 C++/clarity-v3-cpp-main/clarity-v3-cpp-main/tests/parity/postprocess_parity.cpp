// Parity test: box suppression against the oracle.
//
// Cases are chosen for the awkward parts - overlapping clusters, equal scores (stable order
// decides), the >=/> confidence boundary, degenerate and inverted boxes - because those are
// where a reimplementation of cv2.dnn.NMSBoxes drifts.

#include "check.h"
#include "parity/fixture_io.h"
#include "payload/detect/postprocess.h"

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

namespace {
using nlohmann::json;
using clarity::fixture::load_text;
using clarity::payload::detect::Detection;

json load_json(const char* n) { return json::parse(load_text(n)); }

std::vector<Detection> to_dets(const json& arr) {
    std::vector<Detection> out;
    out.reserve(arr.size());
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

// compare as "x1,y1,x2,y2" only - confidence/class ride along but are already covered
std::string shape_of(const std::vector<Detection>& dets) {
    std::string s;
    for (const auto& d : dets) {
        s += std::to_string(static_cast<int>(d.x1)) + "," +
             std::to_string(static_cast<int>(d.y1)) + "," +
             std::to_string(static_cast<int>(d.x2)) + "," +
             std::to_string(static_cast<int>(d.y2)) + ";";
    }
    return s;
}

}  // namespace

int run();

int main() {
    clarity::check::setup();
    return clarity::check::guard(run);
}

int run() {
    using namespace clarity::payload::detect;

    const auto f = load_json("postprocess");
    const double conf = f.at("conf").get<double>();
    const double nms_iou = f.at("iou").get<double>();

    // --- native layout -------------------------------------------------------
    // The fixture's `native` map holds the oracle's kept boxes per case; the matching
    // inputs are reproduced below. Only the geometry and order matter - confidence and
    // class ride along unchanged.
    struct Case { const char* name; std::vector<Detection> dets; };
    std::vector<Case> cases = {
        {"cluster", to_dets(json::parse(R"([[100,100,140,200,0.9,0],[103,104,143,204,0.85,0],
                                          [106,108,146,208,0.8,0],[300,300,340,400,0.7,0]])"))},
        {"disjoint", to_dets(json::parse(R"([[10,10,50,90,0.6,0],[100,10,140,90,0.55,0],
                                           [200,10,240,90,0.95,0]])"))},
        {"ties", to_dets(json::parse(R"([[0,0,40,100,0.5,0],[2,0,42,100,0.5,0],
                                      [200,0,240,100,0.5,0]])"))},
        {"boundary", to_dets(json::parse(R"([[0,0,40,100,0.4499,0],[100,0,140,100,0.45,0],
                                          [200,0,240,100,0.4501,0]])"))},
        {"degenerate", to_dets(json::parse(R"([[50,50,50,50,0.9,0],[60,60,40,40,0.8,0],
                                            [100,100,140,200,0.7,0]])"))},
    };

    for (const auto& c : cases) {
        const auto got = postprocess_native(c.dets, conf, nms_iou);
        const auto want = to_dets(f.at("native").at(c.name));
        CHECK_MSG(got.size() == want.size(),
                  std::string(c.name) + ": kept " + std::to_string(got.size()) + " want " +
                      std::to_string(want.size()));
        for (std::size_t i = 0; i < got.size() && i < want.size(); ++i) {
            CHECK_MSG(got[i].x1 == want[i].x1 && got[i].y1 == want[i].y1 &&
                          got[i].x2 == want[i].x2 && got[i].y2 == want[i].y2,
                      std::string(c.name) + " box " + std::to_string(i) + ": " +
                          shape_of({got[i]}) + " want " + shape_of({want[i]}));
        }
    }

    // --- raw YOLO ------------------------------------------------------------
    {
        // [1, 5, 3]: cx,cy,w,h then one class score per anchor
        const std::vector<double> rows = {
            100, 100, 300,   // cx
            100, 100, 300,   // cy
            20, 20, 20,      // w
            40, 40, 40,      // h
            0.9, 0.6, 0.8,   // class 0
        };
        const auto got = postprocess_raw_yolo(rows, 5, 3, conf, nms_iou);
        const auto want = to_dets(f.at("raw_yolo"));
        CHECK_EQ(got.size(), want.size());
        for (std::size_t i = 0; i < got.size() && i < want.size(); ++i) {
            CHECK_EQ(shape_of({got[i]}), shape_of({want[i]}));
        }
    }

    // --- multi-class argmax --------------------------------------------------
    {
        const std::vector<double> rows = {
            50, 200,    // cx
            50, 200,    // cy
            10, 10,     // w
            20, 20,     // h
            0.3, 0.8,   // class 0
            0.7, 0.2,   // class 1
        };
        const auto got = postprocess_raw_yolo(rows, 6, 2, conf, nms_iou);
        const auto want = to_dets(f.at("raw_multiclass"));
        CHECK_EQ(got.size(), want.size());
        for (std::size_t i = 0; i < got.size() && i < want.size(); ++i) {
            CHECK_EQ(shape_of({got[i]}), shape_of({want[i]}));
            CHECK_EQ(got[i].cls, want[i].cls);   // argmax must pick the second class
        }
    }

    // --- dispatch ------------------------------------------------------------
    CHECK(classify_shape(3, 6, true) == Layout::Native);
    CHECK(classify_shape(5, 3, true) == Layout::RawYolo);
    CHECK(classify_shape(3, 6, false) == Layout::Native);
    CHECK(classify_shape(3, 7, false) == Layout::Unknown);
    CHECK(classify_shape(1, 3, true) == Layout::Unknown);

    // --- iou edge cases ------------------------------------------------------
    {
        Detection a{0, 0, 10, 10, 1, 0};
        Detection b{0, 0, 10, 10, 1, 0};
        CHECK_EQ(iou(a, b), 1.0);
        Detection far{100, 100, 110, 110, 1, 0};
        CHECK_EQ(iou(a, far), 0.0);
        Detection zero{5, 5, 5, 5, 1, 0};
        CHECK_EQ(iou(zero, zero), 0.0);           // union of two zero boxes
        Detection half{0, 0, 10, 5, 1, 0};
        CHECK_NEAR(iou(a, half), 0.5, 1e-12);
    }

    return clarity::check::finish("postprocess_parity");
}
