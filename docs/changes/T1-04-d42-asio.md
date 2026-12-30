# T1-04 D42: ASIO support on Windows

Windows builds now offer the ASIO driver type in Audio settings, using the ASIO SDK 2.3
headers inside JUCE under Steinberg's GPLv3 option (owner's choice, 2026-12-29).

- Windows audio stays the default. A saved ASIO device that will not open at startup is
  replaced by a Windows audio device, never by another ASIO driver.
- `AlienDeviceTiming --type ASIO` works in the same build.
- The About box and the manual carry Steinberg's trademark sentence.
- Third-party notices now say JUCE is used under the AGPLv3.

Still needed before release: the ASIO Compatible logo (About box, and web pages that
mention ASIO). Not tested: no ASIO interface or vendor driver has been tried.
