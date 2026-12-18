#pragma once
// MIDI-10 / PARITY-41: real Windows MIDI Services App SDK enumerate + open.
// Included from Midi2UmpInput.h only when ALIEN_HAVE_WINDOWS_MIDI_SERVICES is set.
// Requires the Windows.Devices.Midi2 projection (NuGet / vcpkg microsoft-windows-devices-midi2).
#if !defined(ALIEN_HAVE_WINDOWS_MIDI_SERVICES) || !defined(_WIN32)
#error WindowsMidiServicesAppSdk.h requires ALIEN_HAVE_WINDOWS_MIDI_SERVICES on Windows
#endif

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Devices.Midi2.h>
#include <winrt/Windows.Devices.Midi2.Enumeration.h>

#include <atomic>
#include <string>

namespace alien::midi2 {
namespace detail {

inline std::string narrow(winrt::hstring const& value) {
    return winrt::to_string(value);
}

class AppSdkUmpInputConnection final : public UmpInputConnection {
public:
    AppSdkUmpInputConnection(winrt::Windows::Devices::Midi2::MidiSession session,
                             winrt::Windows::Devices::Midi2::MidiEndpointConnection connection,
                             MidiInputPipe& pipe,
                             MidiInputPipe::Token token)
        : session_(std::move(session)), connection_(std::move(connection)), pipe_(pipe), token_(token) {
        messageToken_ = connection_.MessageReceived(
            [this](winrt::Windows::Devices::Midi2::IMidiMessageReceivedEventSource const&,
                   winrt::Windows::Devices::Midi2::MidiMessageReceivedEventArgs const& args) {
                if (!accepting_.load(std::memory_order_acquire)) return;
                std::uint32_t w0 = 0, w1 = 0, w2 = 0, w3 = 0;
                const auto count = static_cast<std::size_t>(args.FillWords(w0, w1, w2, w3));
                if (count == 0 || count > 4) return;
                const std::uint32_t words[4] = {w0, w1, w2, w3};
                feedPipe(pipe_, token_, words, count, 0.0);
            });
    }

    ~AppSdkUmpInputConnection() override { teardown(); }

    bool openService() {
        try {
            return connection_ && connection_.Open();
        } catch (...) {
            return false;
        }
    }

    void start() override { accepting_.store(true, std::memory_order_release); }

    void stop() override {
        accepting_.store(false, std::memory_order_release);
        teardown();
    }

private:
    void teardown() noexcept {
        try {
            if (messageToken_) {
                connection_.MessageReceived(messageToken_);
                messageToken_ = {};
            }
            if (session_ && connection_) {
                session_.DisconnectEndpointConnection(connection_.ConnectionId());
            }
            connection_ = nullptr;
            if (session_) {
                session_.Close();
                session_ = nullptr;
            }
        } catch (...) {
            connection_ = nullptr;
            session_ = nullptr;
            messageToken_ = {};
        }
    }

    winrt::Windows::Devices::Midi2::MidiSession session_{nullptr};
    winrt::Windows::Devices::Midi2::MidiEndpointConnection connection_{nullptr};
    winrt::event_token messageToken_{};
    MidiInputPipe& pipe_;
    MidiInputPipe::Token token_;
    std::atomic<bool> accepting_{false};
};

class AppSdkWindowsMidiServices final : public WindowsMidiServicesSdk {
public:
    Availability probe() override {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            if (!winrt::Windows::Devices::Midi2::MidiApi::EnsureServiceAvailable()) {
                refuse_ = Availability::serviceUnavailable;
                return refuse_;
            }
            refuse_ = Availability::ready;
            return refuse_;
        } catch (...) {
            refuse_ = Availability::serviceUnavailable;
            return refuse_;
        }
    }

    std::vector<UmpEndpoint> enumerate() override {
        std::vector<UmpEndpoint> out;
        if (probe() != Availability::ready) return out;
        try {
            using winrt::Windows::Devices::Midi2::Enumeration::MidiEndpointDeviceInformation;
            using winrt::Windows::Devices::Midi2::Enumeration::MidiEndpointDeviceInformationFilters;
            using winrt::Windows::Devices::Midi2::Enumeration::MidiEndpointDeviceInformationSortOrder;
            const auto endpoints = MidiEndpointDeviceInformation::FindAll(
                MidiEndpointDeviceInformationSortOrder::Name,
                MidiEndpointDeviceInformationFilters::AllStandardEndpoints);
            out.reserve(endpoints.Size());
            for (auto const& endpoint : endpoints) {
                UmpEndpoint item;
                item.identifier = narrow(endpoint.EndpointDeviceId());
                item.name = narrow(endpoint.Name());
                item.umpCapable = true;
                out.push_back(std::move(item));
            }
            refuse_ = Availability::ready;
        } catch (...) {
            refuse_ = Availability::openFailed;
            out.clear();
        }
        return out;
    }

    std::unique_ptr<UmpInputConnection> openEndpoint(const std::string& id, MidiInputPipe& pipe,
                                                     MidiInputPipe::Token token) override {
        if (id.empty() || token == 0) {
            refuse_ = Availability::refused;
            return {};
        }
        if (probe() != Availability::ready) return {};
        try {
            auto session = winrt::Windows::Devices::Midi2::MidiSession::Create(L"Alien Studio UMP input");
            if (!session) {
                refuse_ = Availability::openFailed;
                return {};
            }
            auto connection = session.CreateEndpointConnection(winrt::to_hstring(id));
            if (!connection) {
                session.Close();
                refuse_ = Availability::noEndpoint;
                return {};
            }
            auto owned = std::make_unique<AppSdkUmpInputConnection>(std::move(session), std::move(connection),
                                                                     pipe, token);
            // Open before returning so selectEndpoint only succeeds on a live endpoint.
            // Accepting stays false until start(); MessageReceived is gated.
            if (!owned->openService()) {
                owned->stop();
                refuse_ = Availability::openFailed;
                return {};
            }
            refuse_ = Availability::ready;
            return owned;
        } catch (...) {
            refuse_ = Availability::openFailed;
            return {};
        }
    }

    Availability lastRefuse() const noexcept override { return refuse_; }

private:
    Availability refuse_{Availability::sdkRuntimeUnavailable};
};

} // namespace detail

inline std::unique_ptr<WindowsMidiServicesSdk> makeWindowsMidiServicesAppSdk() {
    return std::make_unique<detail::AppSdkWindowsMidiServices>();
}

} // namespace alien::midi2
