#include "core/ink.h"

#include <algorithm>

namespace core {

void InkFade::Configure(double holdSec, double fadeSec) {
    hold_ = std::max(0.0, holdSec);
    fade_ = std::max(0.0, fadeSec);
}

void InkFade::StrokeStarted() {
    active_ = true;
    drawing_ = true;
}

void InkFade::StrokeEnded(double now) {
    active_ = true;
    drawing_ = false;
    lastEnd_ = now;
}

void InkFade::Reset() {
    active_ = false;
    drawing_ = false;
}

InkFade::Phase InkFade::At(double now) const {
    if (!active_) return Phase::Idle;
    if (drawing_) return Phase::Drawing;
    double t = now - lastEnd_;
    if (t < hold_) return Phase::Waiting;
    if (t < hold_ + fade_) return Phase::Fading;
    return Phase::Done;
}

double InkFade::Opacity(double now) const {
    switch (At(now)) {
    case Phase::Fading: return 1.0 - (now - lastEnd_ - hold_) / fade_;
    case Phase::Done: return 0.0;
    default: return 1.0;
    }
}

double InkFade::NextEventIn(double now) const {
    switch (At(now)) {
    case Phase::Waiting: return lastEnd_ + hold_ - now;
    case Phase::Fading: return lastEnd_ + hold_ + fade_ - now;
    case Phase::Done: return 0.0;
    default: return -1.0;
    }
}

}  // namespace core
