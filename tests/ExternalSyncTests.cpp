#include "ExternalSyncEngine.h"
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}

int main() {
    using namespace alien;
    ExternalSyncMailbox<4> mailbox;
    const auto generation = mailbox.advanceGeneration();
    SyncCommand first{generation, SyncSource::midiClock, SyncAction::start, 0.0, 120.0, 0, 1.0};
    SyncCommand second{generation, SyncSource::midiClock, SyncAction::setPosition, 3.5, 120.0, 0, 2.0};
    require(mailbox.publish(first), "mailbox accepts first command");
    require(mailbox.publish(second), "mailbox accepts second command");
    SyncCommand read{};
    require(mailbox.consume(read) && read.action == SyncAction::start, "mailbox preserves command order");
    require(mailbox.consume(read) && read.position == 3.5, "mailbox preserves payload");
    require(!mailbox.consume(read), "mailbox reports empty after draining");

    require(mailbox.publish(first), "mailbox accepts queued command before generation switch");
    const auto nextGeneration = mailbox.advanceGeneration();
    SyncCommand current{nextGeneration, SyncSource::osc, SyncAction::setTempo, 0.0, 96.0, 0, 3.0};
    require(mailbox.publish(current), "mailbox accepts command in current generation");
    require(mailbox.consume(read) && read.generation == nextGeneration && read.tempo == 96.0,
        "stale commands are discarded after source generation changes");
    require(!mailbox.consume(read), "stale command does not survive generation switch");

    require(mailbox.publish(current), "mailbox accepts command for overflow test");
    require(mailbox.publish(current), "mailbox accepts second command for overflow test");
    require(mailbox.publish(current), "mailbox accepts third command for overflow test");
    require(!mailbox.publish(current) && mailbox.overflowCount() == 1,
        "full mailbox refuses writes and counts overflow");
    while (mailbox.consume(read)) {}
    require(!mailbox.publish(SyncCommand{nextGeneration, SyncSource::internal, SyncAction::setTempo,
        0.0, std::numeric_limits<double>::quiet_NaN(), 0, 4.0}),
        "non-finite tempo is refused before entering mailbox");
    return 0;
}
