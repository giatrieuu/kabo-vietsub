#include "flash_activex_loader.h"

#include <windows.h>
#include <objbase.h>
#include <oleauto.h>

#include <cwctype>
#include <string>
#include <vector>

namespace FlashActiveX {
namespace {

constexpr GUID kClsidShockwaveFlash = {
    0xD27CDB6E, 0xAE6D, 0x11CF, {0x96, 0xB8, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}
};

constexpr wchar_t kClsidShockwaveFlashStr[] = L"{D27CDB6E-AE6D-11cf-96B8-444553540000}";
constexpr wchar_t kTypeLibShockwaveFlashStr[] = L"{D27CDB6B-AE6D-11cf-96B8-444553540000}";
constexpr wchar_t kInterfaceIShockwaveFlashStr[] = L"{D27CDB6C-AE6D-11cf-96B8-444553540000}";
constexpr wchar_t kInterfaceDShockwaveFlashEventsStr[] = L"{D27CDB6D-AE6D-11cf-96B8-444553540000}";
constexpr wchar_t kProxyStubInterfaceStr[] = L"{00020424-0000-0000-C000-000000000046}";
constexpr wchar_t kProxyStubDispatchStr[] = L"{00020420-0000-0000-C000-000000000046}";
constexpr wchar_t kFlashDescription[] = L"Shockwave Flash Object";
constexpr wchar_t kFlashVersionIndependentProgId[] = L"ShockwaveFlash.ShockwaveFlash";
constexpr wchar_t kFlashCurrentProgId[] = L"ShockwaveFlash.ShockwaveFlash.34";

constexpr wchar_t const* kImplementedCategories[] = {
    L"{7DD95801-9882-11CF-9FA9-00AA006C42C4}",  // CATID_SafeForScripting
    L"{7DD95802-9882-11CF-9FA9-00AA006C42C4}",  // CATID_SafeForInitializing
    L"{40FC6ED4-2438-11CF-A3DB-080036F12502}",  // CATID_Control
    L"{40FC6ED5-2438-11CF-A3DB-080036F12502}",  // CATID_Programmable
};

constexpr int kMinFlashMajorVersion = 1;
constexpr int kMaxFlashMajorVersion = 34;

// 11000 uses IE11 mode for pages without X-UA-Compatible while still honoring
// <meta http-equiv="X-UA-Compatible" content="IE=EmulateIE7"> on 4399's KBgameindex.html
// so swfobject.js v1.5 (window.attachEvent) keeps working. 11001 would ignore that meta tag.
constexpr DWORD kIe11HonorMetaEmulationMode = 11000;
constexpr size_t kMaxExecutablePathChars = 32768;

class RegKeyGuard {
public:
    RegKeyGuard() = default;
    explicit RegKeyGuard(HKEY key) : key_(key) {}
    ~RegKeyGuard() { Reset(); }

    RegKeyGuard(const RegKeyGuard&) = delete;
    RegKeyGuard& operator=(const RegKeyGuard&) = delete;

    HKEY Get() const { return key_; }
    HKEY* Put() {
        Reset();
        return &key_;
    }

    void Reset() {
        if (key_ != nullptr) {
            RegCloseKey(key_);
            key_ = nullptr;
        }
    }

private:
    HKEY key_ = nullptr;
};

class HkcrOverrideGuard {
public:
    // Redirect only HKEY_CLASSES_ROOT (never HKEY_LOCAL_MACHINE) so oleaut32/combase
    // continue resolving system registry keys during DllRegisterServer.
    explicit HkcrOverrideGuard(HKEY targetKey) {
        if (targetKey != nullptr) {
            active_ = (RegOverridePredefKey(HKEY_CLASSES_ROOT, targetKey) == ERROR_SUCCESS);
        }
    }

    ~HkcrOverrideGuard() {
        if (active_) {
            RegOverridePredefKey(HKEY_CLASSES_ROOT, nullptr);
        }
    }

    HkcrOverrideGuard(const HkcrOverrideGuard&) = delete;
    HkcrOverrideGuard& operator=(const HkcrOverrideGuard&) = delete;

    bool Active() const { return active_; }

private:
    bool active_ = false;
};

class ModuleGuard {
public:
    explicit ModuleGuard(HMODULE module) : module_(module) {}
    ~ModuleGuard() {
        if (module_ != nullptr) {
            FreeLibrary(module_);
        }
    }

    ModuleGuard(const ModuleGuard&) = delete;
    ModuleGuard& operator=(const ModuleGuard&) = delete;

    HMODULE Get() const { return module_; }

private:
    HMODULE module_ = nullptr;
};

bool FileExists(const std::wstring& path) {
    if (path.empty()) return false;
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::wstring ToLowerCopy(const std::wstring& input) {
    std::wstring output = input;
    for (wchar_t& ch : output) {
        ch = static_cast<wchar_t>(std::towlower(ch));
    }
    return output;
}

std::wstring GetCurrentExecutablePath() {
    std::vector<wchar_t> buffer(MAX_PATH, L'\0');
    while (buffer.size() <= kMaxExecutablePathChars) {
        const DWORD length = GetModuleFileNameW(
            nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) {
            return {};
        }
        if (length < buffer.size() - 1) {
            return std::wstring(buffer.data(), length);
        }
        if (buffer.size() >= kMaxExecutablePathChars) {
            break;
        }
        const size_t nextSize = buffer.size() * 2;
        buffer.resize(nextSize > kMaxExecutablePathChars ? kMaxExecutablePathChars : nextSize, L'\0');
    }
    return {};
}

void SplitExecutablePath(const std::wstring& exePath,
                         std::wstring& outDir,
                         std::wstring& outFileName) {
    const size_t slashPos = exePath.find_last_of(L"\\/");
    if (slashPos == std::wstring::npos) {
        outDir.clear();
        outFileName = exePath;
        return;
    }
    outDir = exePath.substr(0, slashPos);
    outFileName = exePath.substr(slashPos + 1);
}

std::wstring LocatePortableFlashOcx(const std::wstring& exeDir) {
    if (exeDir.empty()) return {};

    const std::wstring primaryPath = exeDir + L"\\Flash64.ocx";
    if (FileExists(primaryPath)) {
        return primaryPath;
    }

    WIN32_FIND_DATAW findData{};
    const std::wstring pattern = exeDir + L"\\Flash64*.ocx";
    HANDLE findHandle = FindFirstFileW(pattern.c_str(), &findData);
    if (findHandle == INVALID_HANDLE_VALUE) {
        return {};
    }

    std::wstring preferredCandidate;
    std::wstring nonDebugCandidate;
    std::wstring anyCandidate;

    do {
        if ((findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            continue;
        }
        const std::wstring fileName(findData.cFileName);
        const std::wstring fullPath = exeDir + L"\\" + fileName;
        const std::wstring lowerName = ToLowerCopy(fileName);
        const bool isDebug = lowerName.find(L"debug") != std::wstring::npos;
        const bool isLegacy = lowerName.find(L"legacy") != std::wstring::npos;

        if (anyCandidate.empty()) {
            anyCandidate = fullPath;
        }
        if (!isDebug && nonDebugCandidate.empty()) {
            nonDebugCandidate = fullPath;
        }
        if (!isDebug && !isLegacy && preferredCandidate.empty()) {
            preferredCandidate = fullPath;
        }
    } while (FindNextFileW(findHandle, &findData));

    FindClose(findHandle);

    if (!preferredCandidate.empty()) return preferredCandidate;
    if (!nonDebugCandidate.empty()) return nonDebugCandidate;
    return anyCandidate;
}

bool EnsureRegKey(HKEY root, const std::wstring& subKey) {
    RegKeyGuard key;
    const LONG status = RegCreateKeyExW(
        root, subKey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE,
        KEY_WRITE | KEY_WOW64_64KEY, nullptr, key.Put(), nullptr);
    return status == ERROR_SUCCESS;
}

bool SetRegStringValue(HKEY root,
                       const std::wstring& subKey,
                       const wchar_t* valueName,
                       const std::wstring& value) {
    RegKeyGuard key;
    LONG status = RegCreateKeyExW(
        root, subKey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE,
        KEY_WRITE | KEY_WOW64_64KEY, nullptr, key.Put(), nullptr);
    if (status != ERROR_SUCCESS) {
        return false;
    }
    const DWORD byteCount = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
    status = RegSetValueExW(
        key.Get(), valueName, 0, REG_SZ,
        reinterpret_cast<const BYTE*>(value.c_str()), byteCount);
    return status == ERROR_SUCCESS;
}

bool SetRegDwordValue(HKEY root,
                      const std::wstring& subKey,
                      const wchar_t* valueName,
                      DWORD value) {
    RegKeyGuard key;
    LONG status = RegCreateKeyExW(
        root, subKey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE,
        KEY_WRITE | KEY_WOW64_64KEY, nullptr, key.Put(), nullptr);
    if (status != ERROR_SUCCESS) {
        return false;
    }
    status = RegSetValueExW(
        key.Get(), valueName, 0, REG_DWORD,
        reinterpret_cast<const BYTE*>(&value), sizeof(value));
    return status == ERROR_SUCCESS;
}

bool HasValidExistingRegistration(std::wstring& existingPath) {
    existingPath.clear();
    const std::wstring inprocKeyPath =
        std::wstring(L"CLSID\\") + kClsidShockwaveFlashStr + L"\\InprocServer32";

    RegKeyGuard key;
    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, inprocKeyPath.c_str(), 0,
                      KEY_READ | KEY_WOW64_64KEY, key.Put()) != ERROR_SUCCESS) {
        return false;
    }

    DWORD valueType = 0;
    DWORD byteCount = 0;
    if (RegQueryValueExW(key.Get(), nullptr, nullptr, &valueType, nullptr, &byteCount) != ERROR_SUCCESS) {
        return false;
    }
    if ((valueType != REG_SZ && valueType != REG_EXPAND_SZ) || byteCount == 0) {
        return false;
    }

    std::vector<wchar_t> buffer((byteCount / sizeof(wchar_t)) + 2, L'\0');
    if (RegQueryValueExW(key.Get(), nullptr, nullptr, &valueType,
                         reinterpret_cast<BYTE*>(buffer.data()), &byteCount) != ERROR_SUCCESS) {
        return false;
    }

    std::wstring path(buffer.data());
    if (valueType == REG_EXPAND_SZ) {
        const DWORD expandedChars = ExpandEnvironmentStringsW(path.c_str(), nullptr, 0);
        if (expandedChars > 0) {
            std::vector<wchar_t> expanded(expandedChars, L'\0');
            if (ExpandEnvironmentStringsW(path.c_str(), expanded.data(), expandedChars) > 0) {
                path = expanded.data();
            }
        }
    }

    while (!path.empty() && (path.front() == L' ' || path.front() == L'"')) {
        path.erase(path.begin());
    }
    while (!path.empty() && (path.back() == L' ' || path.back() == L'"')) {
        path.pop_back();
    }

    if (!FileExists(path)) {
        return false;
    }
    existingPath = path;
    return true;
}

void EnsureIeActiveXPreApproved(const std::wstring& exeFileName) {
    // WebBrowser runs with put_Silent(VARIANT_TRUE), which silently denies ActiveX controls
    // that are not pre-approved for IE under HKCU.
    const std::wstring preApprovedPath =
        std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\Ext\\PreApproved\\") +
        kClsidShockwaveFlashStr;
    EnsureRegKey(HKEY_CURRENT_USER, preApprovedPath);

    const std::wstring allowedDomainsPath =
        std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\Ext\\Stats\\") +
        kClsidShockwaveFlashStr + L"\\iexplore\\AllowedDomains\\*";
    EnsureRegKey(HKEY_CURRENT_USER, allowedDomainsPath);

    // Clear any user-disabled ActiveX flag (Flags=1) if previously set in IE Manage Add-ons.
    const std::wstring extSettingsPath =
        std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\Ext\\Settings\\") +
        kClsidShockwaveFlashStr;
    RegKeyGuard settingsKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, extSettingsPath.c_str(), 0,
                      KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY,
                      settingsKey.Put()) == ERROR_SUCCESS) {
        RegDeleteValueW(settingsKey.Get(), L"Flags");
    }

    if (!exeFileName.empty()) {
        SetRegDwordValue(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Internet Explorer\\Main\\FeatureControl\\FEATURE_BROWSER_EMULATION",
            exeFileName.c_str(),
            kIe11HonorMetaEmulationMode);
    }
}

void TryInvokeDllRegisterServerInHkcu(const std::wstring& ocxPath) {
    // Load the OCX before redirecting HKCR so DllMain and dependent DLL loads see real HKCR.
    ModuleGuard ocxModule(LoadLibraryExW(ocxPath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH));
    if (ocxModule.Get() == nullptr) {
        return;
    }

    using PfnDllRegisterServer = HRESULT(STDAPICALLTYPE*)();
    const FARPROC rawProc = GetProcAddress(ocxModule.Get(), "DllRegisterServer");
    if (rawProc == nullptr) {
        return;
    }
    const auto registerServer =
        reinterpret_cast<PfnDllRegisterServer>(reinterpret_cast<void*>(rawProc));

    // Keep userClassesKey alive strictly longer than hkcrOverride (destruction order is reverse).
    RegKeyGuard userClassesKey;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Classes", 0, nullptr,
                        REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS | KEY_WOW64_64KEY,
                        nullptr, userClassesKey.Put(), nullptr) != ERROR_SUCCESS) {
        return;
    }

    HkcrOverrideGuard hkcrOverride(userClassesKey.Get());
    if (!hkcrOverride.Active()) {
        return;
    }

    // Best effort: some Flash builds still touch HKLM directly and return E_ACCESSDENIED
    // without admin rights. WritePerUserFlashComKeys() below guarantees complete HKCU keys.
    (void)registerServer();
}

bool WritePerUserFlashComKeys(const std::wstring& ocxPath) {
    const std::wstring classesRoot = L"Software\\Classes\\";
    const std::wstring clsidBase = classesRoot + L"CLSID\\" + kClsidShockwaveFlashStr;

    bool ok = true;
    ok = SetRegStringValue(HKEY_CURRENT_USER, clsidBase, nullptr, kFlashDescription) && ok;
    ok = SetRegStringValue(HKEY_CURRENT_USER, clsidBase + L"\\InprocServer32", nullptr, ocxPath) && ok;
    ok = SetRegStringValue(HKEY_CURRENT_USER, clsidBase + L"\\InprocServer32", L"ThreadingModel", L"Apartment") && ok;
    ok = SetRegStringValue(HKEY_CURRENT_USER, clsidBase + L"\\ProgID", nullptr, kFlashCurrentProgId) && ok;
    ok = SetRegStringValue(HKEY_CURRENT_USER, clsidBase + L"\\VersionIndependentProgID", nullptr, kFlashVersionIndependentProgId) && ok;
    ok = EnsureRegKey(HKEY_CURRENT_USER, clsidBase + L"\\Control") && ok;
    ok = EnsureRegKey(HKEY_CURRENT_USER, clsidBase + L"\\Programmable") && ok;
    ok = SetRegStringValue(HKEY_CURRENT_USER, clsidBase + L"\\TypeLib", nullptr, kTypeLibShockwaveFlashStr) && ok;
    ok = SetRegStringValue(HKEY_CURRENT_USER, clsidBase + L"\\Version", nullptr, L"1.0") && ok;
    ok = SetRegStringValue(HKEY_CURRENT_USER, clsidBase + L"\\MiscStatus", nullptr, L"0") && ok;
    ok = SetRegStringValue(HKEY_CURRENT_USER, clsidBase + L"\\MiscStatus\\1", nullptr, L"131473") && ok;
    EnsureRegKey(HKEY_CURRENT_USER, clsidBase + L"\\EnableFullPage\\.swf");

    for (const wchar_t* categoryId : kImplementedCategories) {
        ok = EnsureRegKey(HKEY_CURRENT_USER, clsidBase + L"\\Implemented Categories\\" + categoryId) && ok;
    }

    // Version-independent ProgID
    const std::wstring progIdBase = classesRoot + kFlashVersionIndependentProgId;
    ok = SetRegStringValue(HKEY_CURRENT_USER, progIdBase, nullptr, kFlashDescription) && ok;
    ok = SetRegStringValue(HKEY_CURRENT_USER, progIdBase + L"\\CLSID", nullptr, kClsidShockwaveFlashStr) && ok;
    ok = SetRegStringValue(HKEY_CURRENT_USER, progIdBase + L"\\CurVer", nullptr, kFlashCurrentProgId) && ok;

    // Versioned ProgIDs (.1 through .34; swfobject.js probes .7, .6, .3, and unversioned).
    for (int major = kMinFlashMajorVersion; major <= kMaxFlashMajorVersion; ++major) {
        const std::wstring versionedProgId =
            progIdBase + L"." + std::to_wstring(major);
        ok = SetRegStringValue(HKEY_CURRENT_USER, versionedProgId, nullptr, kFlashDescription) && ok;
        ok = SetRegStringValue(HKEY_CURRENT_USER, versionedProgId + L"\\CLSID", nullptr, kClsidShockwaveFlashStr) && ok;
    }

    // MIME content types & .swf association
    const std::wstring swfMimePath = classesRoot + L"MIME\\Database\\Content Type\\application/x-shockwave-flash";
    ok = SetRegStringValue(HKEY_CURRENT_USER, swfMimePath, L"CLSID", kClsidShockwaveFlashStr) && ok;
    ok = SetRegStringValue(HKEY_CURRENT_USER, swfMimePath, L"Extension", L".swf") && ok;

    const std::wstring splMimePath = classesRoot + L"MIME\\Database\\Content Type\\application/futuresplash";
    ok = SetRegStringValue(HKEY_CURRENT_USER, splMimePath, L"CLSID", kClsidShockwaveFlashStr) && ok;
    ok = SetRegStringValue(HKEY_CURRENT_USER, splMimePath, L"Extension", L".spl") && ok;

    SetRegStringValue(HKEY_CURRENT_USER, classesRoot + L".swf", nullptr, kFlashVersionIndependentProgId);
    SetRegStringValue(HKEY_CURRENT_USER, classesRoot + L".swf", L"Content Type", L"application/x-shockwave-flash");

    // Standard OLE automation interface entries (refreshed by RegisterTypeLibForUser below).
    const std::wstring iFlashBase = classesRoot + L"Interface\\" + kInterfaceIShockwaveFlashStr;
    SetRegStringValue(HKEY_CURRENT_USER, iFlashBase, nullptr, L"IShockwaveFlash");
    SetRegStringValue(HKEY_CURRENT_USER, iFlashBase + L"\\ProxyStubClsid32", nullptr, kProxyStubInterfaceStr);
    SetRegStringValue(HKEY_CURRENT_USER, iFlashBase + L"\\TypeLib", nullptr, kTypeLibShockwaveFlashStr);
    SetRegStringValue(HKEY_CURRENT_USER, iFlashBase + L"\\TypeLib", L"Version", L"1.0");

    const std::wstring iEventsBase = classesRoot + L"Interface\\" + kInterfaceDShockwaveFlashEventsStr;
    SetRegStringValue(HKEY_CURRENT_USER, iEventsBase, nullptr, L"_IShockwaveFlashEvents");
    SetRegStringValue(HKEY_CURRENT_USER, iEventsBase + L"\\ProxyStubClsid32", nullptr, kProxyStubDispatchStr);
    SetRegStringValue(HKEY_CURRENT_USER, iEventsBase + L"\\TypeLib", nullptr, kTypeLibShockwaveFlashStr);
    SetRegStringValue(HKEY_CURRENT_USER, iEventsBase + L"\\TypeLib", L"Version", L"1.0");

    return ok;
}

void RegisterPerUserFlashTypeLib(const std::wstring& ocxPath) {
    ITypeLib* typeLib = nullptr;
    const HRESULT loadHr = LoadTypeLib(ocxPath.c_str(), &typeLib);
    if (FAILED(loadHr) || typeLib == nullptr) {
        return;
    }

    using PfnRegisterTypeLibForUser =
        HRESULT(STDAPICALLTYPE*)(ITypeLib*, OLECHAR*, OLECHAR*);
    if (const HMODULE oleAut32 = GetModuleHandleW(L"oleaut32.dll"); oleAut32 != nullptr) {
        if (const FARPROC rawProc = GetProcAddress(oleAut32, "RegisterTypeLibForUser");
            rawProc != nullptr) {
            const auto registerForUser =
                reinterpret_cast<PfnRegisterTypeLibForUser>(reinterpret_cast<void*>(rawProc));
            (void)registerForUser(typeLib, const_cast<OLECHAR*>(ocxPath.c_str()), nullptr);
        }
    }

    typeLib->Release();
}

}  // namespace

bool VerifyFlashComLoadable() {
    IDispatch* dispatch = nullptr;
    const HRESULT createHr = CoCreateInstance(
        kClsidShockwaveFlash, nullptr, CLSCTX_INPROC_SERVER,
        IID_IDispatch, reinterpret_cast<void**>(&dispatch));
    if (FAILED(createHr) || dispatch == nullptr) {
        return false;
    }

    LPOLESTR memberName = const_cast<LPOLESTR>(L"GetVariable");
    DISPID dispId = DISPID_UNKNOWN;
    const HRESULT dispHr = dispatch->GetIDsOfNames(
        IID_NULL, &memberName, 1, LOCALE_SYSTEM_DEFAULT, &dispId);
    dispatch->Release();
    return SUCCEEDED(dispHr) && dispId != DISPID_UNKNOWN;
}

RegistrationResult EnsurePortableFlashRegistered() {
    RegistrationResult result;

    std::wstring exeDir;
    std::wstring exeFileName;
    SplitExecutablePath(GetCurrentExecutablePath(), exeDir, exeFileName);

    EnsureIeActiveXPreApproved(exeFileName);

    const std::wstring portableOcxPath = LocatePortableFlashOcx(exeDir);
    if (!portableOcxPath.empty()) {
        result.ocxPath = portableOcxPath;
        TryInvokeDllRegisterServerInHkcu(portableOcxPath);
        const bool keysWritten = WritePerUserFlashComKeys(portableOcxPath);
        RegisterPerUserFlashTypeLib(portableOcxPath);
        result.registeredPortable = keysWritten;
    } else {
        std::wstring existingPath;
        if (HasValidExistingRegistration(existingPath)) {
            result.ocxPath = existingPath;
        }
    }

    result.available = VerifyFlashComLoadable();
    return result;
}

}  // namespace FlashActiveX
