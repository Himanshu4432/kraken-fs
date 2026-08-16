#include "kraken/service/service_manager.hpp"
#include "kraken/service/sync_daemon.hpp"
#include "kraken/core/logger.hpp"
#include "kraken/core/path_utils.hpp"
#include <memory>

namespace kraken::service {

SERVICE_STATUS_HANDLE ServiceManager::s_status_handle = nullptr;
SERVICE_STATUS ServiceManager::s_service_status{};
HANDLE ServiceManager::s_stop_event = nullptr;

static std::unique_ptr<SyncDaemon> s_daemon_instance;

Status ServiceManager::InstallService(std::wstring_view binary_path) {
    std::wstring path = binary_path.empty() ? L"" : std::wstring(binary_path);
    if (path.empty()) {
        wchar_t mod_path[MAX_PATH];
        GetModuleFileNameW(nullptr, mod_path, MAX_PATH);
        path = mod_path;
    }

    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CREATE_SERVICE);
    if (!scm) {
        return Status(KrakenError::AccessDenied, "Cannot open Service Control Manager (Administrator rights required)");
    }

    SC_HANDLE svc = CreateServiceW(
        scm,
        SERVICE_NAME,
        DISPLAY_NAME,
        SERVICE_ALL_ACCESS,
        SERVICE_WIN32_OWN_PROCESS,
        SERVICE_AUTO_START,
        SERVICE_ERROR_NORMAL,
        path.c_str(),
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        nullptr
    );

    if (!svc) {
        DWORD err = GetLastError();
        CloseServiceHandle(scm);
        return Status(KrakenError::AccessDenied, "CreateService failed with error " + std::to_string(err));
    }

    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    KRAKEN_LOG_INFO("ServiceManager", "Service {} installed successfully", path_utils::Utf16ToUtf8(SERVICE_NAME));
    return Status::OK();
}

Status ServiceManager::UninstallService() {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ALL_ACCESS);
    if (!scm) return Status(KrakenError::AccessDenied, "Cannot open Service Control Manager");

    SC_HANDLE svc = OpenServiceW(scm, SERVICE_NAME, DELETE);
    if (!svc) {
        CloseServiceHandle(scm);
        return Status(KrakenError::FileNotFound, "Service not found");
    }

    BOOL del_ok = DeleteService(svc);
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);

    if (!del_ok) {
        return Status(KrakenError::AccessDenied, "DeleteService failed");
    }

    KRAKEN_LOG_INFO("ServiceManager", "Service {} uninstalled successfully", path_utils::Utf16ToUtf8(SERVICE_NAME));
    return Status::OK();
}

Status ServiceManager::StartServiceInstance() {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ALL_ACCESS);
    if (!scm) return Status(KrakenError::AccessDenied, "Cannot open SCM");

    SC_HANDLE svc = OpenServiceW(scm, SERVICE_NAME, SERVICE_START);
    if (!svc) {
        CloseServiceHandle(scm);
        return Status(KrakenError::FileNotFound, "Service not found");
    }

    BOOL ok = StartServiceW(svc, 0, nullptr);
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);

    if (!ok && GetLastError() != ERROR_SERVICE_ALREADY_RUNNING) {
        return Status(KrakenError::ConnectionFailed, "StartService failed");
    }

    return Status::OK();
}

Status ServiceManager::StopServiceInstance() {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ALL_ACCESS);
    if (!scm) return Status(KrakenError::AccessDenied, "Cannot open SCM");

    SC_HANDLE svc = OpenServiceW(scm, SERVICE_NAME, SERVICE_STOP);
    if (!svc) {
        CloseServiceHandle(scm);
        return Status(KrakenError::FileNotFound, "Service not found");
    }

    SERVICE_STATUS status;
    ControlService(svc, SERVICE_CONTROL_STOP, &status);
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return Status::OK();
}

void ServiceManager::RunService() {
    SERVICE_TABLE_ENTRYW service_table[] = {
        { const_cast<LPWSTR>(SERVICE_NAME), ServiceMain },
        { nullptr, nullptr }
    };

    StartServiceCtrlDispatcherW(service_table);
}

void ServiceManager::SetStatus(DWORD current_state, DWORD win32_exit_code, DWORD wait_hint) {
    static DWORD check_point = 1;
    s_service_status.dwCurrentState = current_state;
    s_service_status.dwWin32ExitCode = win32_exit_code;
    s_service_status.dwWaitHint = wait_hint;

    if (current_state == SERVICE_START_PENDING) {
        s_service_status.dwControlsAccepted = 0;
    } else {
        s_service_status.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN;
    }

    if (current_state == SERVICE_RUNNING || current_state == SERVICE_STOPPED) {
        s_service_status.dwCheckPoint = 0;
    } else {
        s_service_status.dwCheckPoint = check_point++;
    }

    SetServiceStatus(s_status_handle, &s_service_status);
}

DWORD WINAPI ServiceManager::ServiceCtrlHandler(DWORD ctrl, DWORD event_type, LPVOID event_data, LPVOID context) {
    (void)event_type;
    (void)event_data;
    (void)context;

    switch (ctrl) {
        case SERVICE_CONTROL_STOP:
        case SERVICE_CONTROL_SHUTDOWN:
            SetStatus(SERVICE_STOP_PENDING, NO_ERROR, 5000);
            if (s_stop_event) {
                SetEvent(s_stop_event);
            }
            if (s_daemon_instance) {
                s_daemon_instance->Stop();
            }
            SetStatus(SERVICE_STOPPED);
            return NO_ERROR;
        default:
            break;
    }
    return NO_ERROR;
}

void WINAPI ServiceManager::ServiceMain(DWORD argc, LPWSTR* argv) {
    (void)argc;
    (void)argv;

    s_service_status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    s_status_handle = RegisterServiceCtrlHandlerExW(SERVICE_NAME, ServiceCtrlHandler, nullptr);
    if (!s_status_handle) return;

    SetStatus(SERVICE_START_PENDING, NO_ERROR, 3000);
    s_stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);

    ClientConfig config;
    s_daemon_instance = std::make_unique<SyncDaemon>(config);
    Status start_res = s_daemon_instance->Start();
    if (!start_res.ok()) {
        SetStatus(SERVICE_STOPPED, ERROR_SERVICE_SPECIFIC_ERROR);
        return;
    }

    SetStatus(SERVICE_RUNNING);
    WaitForSingleObject(s_stop_event, INFINITE);

    if (s_stop_event) {
        CloseHandle(s_stop_event);
        s_stop_event = nullptr;
    }
}

} // namespace kraken::service
