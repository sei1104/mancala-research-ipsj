#pragma once

#include "search_report.hpp"
#include <mpi.h>
#include <utility>

namespace search_report {

// A YGM visit can run inside async_visit or barrier. Charge each interval
// to the innermost phase, so that callbacks never count as waiting.
class PhaseTimer {
  double *active_ = nullptr;
  double since_ = 0;

  void change(double *next) {
    const double now = MPI_Wtime();
    if (active_) *active_ += now - since_;
    active_ = next;
    since_ = now;
  }

public:
  PhaseTimes times{};

  class Scope {
    PhaseTimer &timer_;
    double *previous_;

  public:
    Scope(PhaseTimer &timer, double &phase)
        : timer_(timer), previous_(timer.active_) {
      timer_.change(&phase);
    }
    Scope(const Scope &) = delete;
    ~Scope() { timer_.change(previous_); }
  };
};

template <class Codec> struct TimedCodec {
  using Key = typename Codec::Key;
  const Codec &codec;
  PhaseTimer &timer;

  template <class... Args> Key initial(Args &&...args) const {
    return codec.initial(std::forward<Args>(args)...);
  }

  template <class... Args> void decode(Args &&...args) const {
    codec.decode(std::forward<Args>(args)...);
  }

  template <class... Args> void encode(Args &&...args) const {
    PhaseTimer::Scope phase(timer, timer.times.encoding);
    codec.encode(std::forward<Args>(args)...);
  }
};

} // namespace search_report
