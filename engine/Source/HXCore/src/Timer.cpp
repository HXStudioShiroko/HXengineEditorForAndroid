#include "HXCore/Timer.h"

#include <chrono>

namespace hx {

Timer::Timer() { Reset(); }

double Timer::NowSeconds() const {
    using Clock = std::chrono::steady_clock;
    return std::chrono::duration<double>(Clock::now().time_since_epoch()).count();
}

void Timer::Reset() {
    m_start = NowSeconds();
    m_last = m_start;
    m_delta = 0.0;
    m_frames = 0;
}

double Timer::Tick() {
    const double now = NowSeconds();
    m_delta = now - m_last;
    m_last = now;
    ++m_frames;
    return m_delta;
}

double Timer::TotalSeconds() const { return NowSeconds() - m_start; }

} // namespace hx
