#pragma once

#include <string>

namespace FlashActiveX {

struct RegistrationResult {
    bool available = false;
    bool registeredPortable = false;
    std::wstring ocxPath;
};

// Registers a bundled 64-bit Flash64.ocx next to the executable under HKCU\Software\Classes
// (no Administrator privileges required) and pre-approves the control for silent IE WebBrowser.
// Must be called after CoInitializeEx on the STA thread and before creating Shell.Explorer.2.
RegistrationResult EnsurePortableFlashRegistered();

// Verifies that the 64-bit ShockwaveFlash ActiveX COM server can be instantiated in-process
// and exposes IDispatch::GetVariable.
bool VerifyFlashComLoadable();

}  // namespace FlashActiveX
