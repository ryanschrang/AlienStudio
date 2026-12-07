#pragma once
// Precompiled header for the test executables that share AlienJuceShared (see CMakeLists.txt). It holds
// only third-party headers that almost every test includes: the JUCE modules and the heavier standard
// headers. Never put an Alien Studio header here: those change often, and every test would rebuild.
// It is force-included, so a source file still includes what it uses and builds without it
// (ALIEN_PRECOMPILED_HEADERS=OFF).

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>
