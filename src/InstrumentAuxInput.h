#pragma once
#include "TrackRegistry.h"

namespace alien {

// A receiver track takes the instrument's auxiliary bus in place of its local
// audio sources. The stable source identity survives track moves and renames.
struct InstrumentAuxInput {
    static constexpr int maxBus = 63;
    TrackId source;
    int bus{};  // 0 for no route, 1 for the first auxiliary bus
    bool operator==(const InstrumentAuxInput&) const = default;
    bool valid() const noexcept { return source ? bus >= 1 && bus <= maxBus : bus == 0; }
};

struct InstrumentAuxRoute {
    int source{-1}, bus{}, destination{-1};
    bool operator==(const InstrumentAuxRoute&) const = default;
};
}
