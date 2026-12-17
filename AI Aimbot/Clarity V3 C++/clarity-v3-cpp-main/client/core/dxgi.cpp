#include "core/dxgi.h"

#include <windows.h>
#include <dxgi1_2.h>

#include <wrl/client.h>

#include <algorithm>
#include <cctype>
#include <string>

namespace clarity::core {
namespace {

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                                      nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::string narrow(const wchar_t* s) {
    if (s == nullptr || s[0] == L'\0') return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<std::size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s, -1, out.data(), n, nullptr, nullptr);
    return out;
}

}  // namespace

// oracle main.py:48-77
void console_alert(const std::string& title, const std::vector<std::string>& lines) {
    try {
        HWND hwnd = GetConsoleWindow();                    // :54
        if (!hwnd) {
            AllocConsole();                                // :55
            hwnd = GetConsoleWindow();                     // :56
        }
        if (!hwnd) return;                                 // :57-58
        SetConsoleTitleW(widen(title).c_str());            // :59
        const std::string bar(66, '=');                    // :60
        std::string text = "\r\n" + bar + "\r\n  " + title + "\r\n" + bar + "\r\n";
        for (const std::string& ln : lines) {
            text += "  " + ln + "\r\n";                    // :62-63
        }
        text += bar + "\r\n\r\n";                          // :64
        // the oracle opens CONOUT$ and writes utf-8; the banner text is ASCII, so the
        // bytes on the console are identical
        HANDLE con = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr,
                                 OPEN_EXISTING, 0, nullptr);               // :66
        if (con != INVALID_HANDLE_VALUE) {
            DWORD written = 0;
            WriteFile(con, text.data(), static_cast<DWORD>(text.size()), &written,
                      nullptr);
            CloseHandle(con);                                              // close before any early return
        }
        // topmost so it isn't hidden behind the game or the menu
        // (SWP_NOSIZE | SWP_NOMOVE == 0x0001 | 0x0002, HWND_TOPMOST == (HWND)-1)  :71-73
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE);
    } catch (...) {                                        // :76-77 - never propagate
    }
}

// oracle main.py:80-133
AdapterPick pick_dml_adapter() {
    AdapterPick pick;
    try {
        using Microsoft::WRL::ComPtr;

        ComPtr<IDXGIFactory1> factory;
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())))) {
            return pick;
        }

        int best_index = 0;
        SIZE_T best_vram = 0;
        std::string best_name = "default";

        for (UINT i = 0;; ++i) {
            ComPtr<IDXGIAdapter1> adapter;
            if (factory->EnumAdapters1(i, adapter.GetAddressOf()) != S_OK) break;

            DXGI_ADAPTER_DESC1 desc{};
            if (SUCCEEDED(adapter->GetDesc1(&desc))) {
                std::string name;
                if (desc.Description[0] != L'\0') name = narrow(desc.Description);

                std::string lower = name;
                std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) {
                    return static_cast<char>(std::tolower(c));
                });

                // software renderers are never a useful inference target
                if (lower.find("basic render") == std::string::npos &&
                    desc.DedicatedVideoMemory > best_vram) {
                    best_index = static_cast<int>(i);
                    best_vram = desc.DedicatedVideoMemory;
                    best_name = name;
                }
            }
            adapter.Reset();
        }

        if (best_vram > 0) {
            pick.index = best_index;
            pick.name = best_name;
        }
    } catch (...) {
        // fall through to the default pick
    }
    return pick;
}

}  // namespace clarity::core