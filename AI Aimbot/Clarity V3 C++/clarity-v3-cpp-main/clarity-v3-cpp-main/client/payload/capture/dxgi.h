#pragma once
// Desktop Duplication frame source - the "bettercam" slot (PARITY row E9).
//
// The oracle captures with bettercam.create(output_idx=0, output_color="BGR")
// (oracle main.py:1163-1165) and grabs with self._cap.grab(region=self._region)
// (:1206). bettercam is a wrapper around DXGI Desktop Duplication; this file
// implements the same behaviour directly:
//   * adapter 0 / output 0, BGR8 output
//   * one-shot grab of the region; nullopt when no new frame has arrived since the
//     previous grab (oracle comment :1203-1205)
//   * reinit when the duplication is lost (display mode change), which bettercam
//     does internally so grabs survive resolution switches

#include "payload/capture/capture.h"

namespace clarity::payload::capture {

class DxsiSource final : public FrameSource {
public:
    DxsiSource();
    ~DxsiSource() override;

    DxsiSource(const DxsiSource&) = delete;
    DxsiSource& operator=(const DxsiSource&) = delete;

    std::optional<Frame> grab(const Region& region) override;
    void release() override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace clarity::payload::capture
