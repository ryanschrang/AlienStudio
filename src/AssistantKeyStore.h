#pragma once
// INTEL-01: where the assistant's API keys live: Windows Credential Manager, per Windows user. Never a project, a
// settings file or a log. Other platforms have no store yet and keep nothing.
#include "Assistant.h"

namespace alien::assistant {
bool keyStorageAvailable() noexcept;
bool saveKey(Provider, const juce::String& key);   // an empty key removes it
juce::String loadKey(Provider);                    // empty when there is none
} // namespace alien::assistant
