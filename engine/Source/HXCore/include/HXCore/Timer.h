#pragma once

#include <cstdint>

namespace hx {

class Timer {
public:
    Timer();

    void Reset();
    // Seconds elapsed since the previous Tick() (or Reset()).
    double Tick();
    double TotalSeconds() const;
    double DeltaSeconds() const { return m_delta; }
    uint64_t FrameCount() const { return m_frames; }

private:
    double NowSeconds() const;
    double m_start = 0.0;
    double m_last = 0.0;
    double m_delta = 0.0;
    uint64_t m_frames = 0;
};

} // namespace hx
