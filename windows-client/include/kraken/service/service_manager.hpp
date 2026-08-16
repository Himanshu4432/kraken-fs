#pragma once

#include "kraken/core/result.hpp"
#include <string_view>
#include <windows.h>

namespace kraken::service {

class ServiceManager {
public:
    static constexpr const wchar_t* SERVICE_NAME = L"KrakenSyncService";
    static constexpr const wchar_t* DISPLAY_NAME = L"KrakenFS Windows Cloud Sync Service";

    // Service Control Manager actions
    [[nodiscard]] static Status InstallService(std::wstring_view binary_path = L"");
    [[nodiscard]] static Status UninstallService();
    [[nodiscard]] static Status StartServiceInstance();
    [[nodiscard]] static Status StopServiceInstance();

    // Entry point when invoked by SCM
    static void RunService();

private:
    static void WINAPI ServiceMain(DWORD argc, LPWSTR* argv);
    static DWORD WINAPI ServiceCtrlHandler(DWORD ctrl, DWORD event_type, LPVOID event_data, LPVOID context);
    static void SetStatus(DWORD current_state, DWORD win32_exit_code = NO_ERROR, DWORD wait_hint = 0);

    static SERVICE_STATUS_HANDLE s_status_handle;
    static SERVICE_STATUS s_service_status;
    static HANDLE s_stop_event;
};

} // namespace kraken::service
