#include "AssistantKeyStore.h"
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <wincred.h>
#endif

namespace alien::assistant {
#if JUCE_WINDOWS
namespace {
const wchar_t* target(Provider p) noexcept { return p == Provider::anthropic ? L"AlienStudio/Anthropic" : L"AlienStudio/OpenAI"; }
}
bool keyStorageAvailable() noexcept { return true; }
bool saveKey(Provider provider, const juce::String& key) {
    if (key.isEmpty()) return CredDeleteW(target(provider), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
    const auto bytes = key.getNumBytesAsUTF8();
    if (bytes > CRED_MAX_CREDENTIAL_BLOB_SIZE) return false;
    CREDENTIALW credential{};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = const_cast<wchar_t*>(target(provider));
    credential.CredentialBlobSize = static_cast<DWORD>(bytes);
    credential.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char*>(key.toRawUTF8()));
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return CredWriteW(&credential, 0) != FALSE;
}
juce::String loadKey(Provider provider) {
    PCREDENTIALW credential = nullptr;
    if (!CredReadW(target(provider), CRED_TYPE_GENERIC, 0, &credential)) return {};
    const auto key = juce::String::fromUTF8(reinterpret_cast<const char*>(credential->CredentialBlob),
                                            static_cast<int>(credential->CredentialBlobSize));
    CredFree(credential);
    return key;
}
#else
bool keyStorageAvailable() noexcept { return false; }
bool saveKey(Provider, const juce::String&) { return false; }
juce::String loadKey(Provider) { return {}; }
#endif
} // namespace alien::assistant
