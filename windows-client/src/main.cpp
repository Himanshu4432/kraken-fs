#include "kraken/core/logger.hpp"
#include "kraken/core/path_utils.hpp"
#include "kraken/service/service_manager.hpp"
#include "kraken/service/sync_daemon.hpp"
#include "kraken/security/dpapi_vault.hpp"
#include <iostream>
#include <string>
#include <vector>

void PrintUsage() {
    std::cout << "========================================================\n"
              << " KrakenFS Windows-Native Cloud Sync Client (CfAPI / C++20)\n"
              << "========================================================\n\n"
              << "Usage: kraken_service.exe [options]\n\n"
              << "Options:\n"
              << "  --console                 Run sync engine in interactive console mode\n"
              << "  --install                 Register and install as a Windows Service\n"
              << "  --uninstall               Unregister and remove Windows Service\n"
              << "  --start                   Start the installed Windows Service\n"
              << "  --stop                    Stop the running Windows Service\n"
              << "  --sync-root <path>        Set local sync root path (default: C:\\KrakenFS)\n"
              << "  --filer <url>             Set KrakenFS Filer URL (default: http://localhost:8888)\n"
              << "  --master <url>            Set KrakenFS Master URL (default: http://localhost:9333)\n"
              << "  --db <path>               Set SQLite database path\n"
              << "  --store-token <secret>    Encrypt and store auth token via DPAPI\n"
              << "  --help                    Show this help message\n";
}

int main(int argc, char* argv[]) {
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }

    if (args.empty()) {
        // Invoked by Windows Service Control Manager without args
        kraken::service::ServiceManager::RunService();
        return 0;
    }

    kraken::ClientConfig config;

    for (size_t i = 0; i < args.size(); ++i) {
        const auto& arg = args[i];

        if (arg == "--help" || arg == "-h") {
            PrintUsage();
            return 0;
        } else if (arg == "--install") {
            auto res = kraken::service::ServiceManager::InstallService();
            if (!res.ok()) {
                std::cerr << "Installation failed: " << res.ToString() << "\n";
                return 1;
            }
            std::cout << "Service installed successfully.\n";
            return 0;
        } else if (arg == "--uninstall") {
            auto res = kraken::service::ServiceManager::UninstallService();
            if (!res.ok()) {
                std::cerr << "Uninstallation failed: " << res.ToString() << "\n";
                return 1;
            }
            std::cout << "Service uninstalled successfully.\n";
            return 0;
        } else if (arg == "--start") {
            auto res = kraken::service::ServiceManager::StartServiceInstance();
            if (!res.ok()) {
                std::cerr << "Failed to start service: " << res.ToString() << "\n";
                return 1;
            }
            std::cout << "Service started.\n";
            return 0;
        } else if (arg == "--stop") {
            auto res = kraken::service::ServiceManager::StopServiceInstance();
            if (!res.ok()) {
                std::cerr << "Failed to stop service: " << res.ToString() << "\n";
                return 1;
            }
            std::cout << "Service stopped.\n";
            return 0;
        } else if (arg == "--store-token" && i + 1 < args.size()) {
            std::string token = args[++i];
            auto enc_res = kraken::security::DpapiVault::EncryptSecretString(token);
            if (enc_res.ok()) {
                std::cout << "Encrypted DPAPI Token: " << enc_res.value() << "\n";
            } else {
                std::cerr << "Failed to encrypt token: " << enc_res.error_message() << "\n";
            }
            return 0;
        } else if (arg == "--sync-root" && i + 1 < args.size()) {
            config.sync_root_path = kraken::path_utils::Utf8ToUtf16(args[++i]);
        } else if (arg == "--filer" && i + 1 < args.size()) {
            config.filer_endpoint = args[++i];
        } else if (arg == "--master" && i + 1 < args.size()) {
            config.master_endpoint = args[++i];
        } else if (arg == "--db" && i + 1 < args.size()) {
            config.database_path = kraken::path_utils::Utf8ToUtf16(args[++i]);
        }
    }

    // Run in interactive console mode
    KRAKEN_LOG_INFO("Main", "Starting KrakenFS Sync Engine in console mode...");
    kraken::service::SyncDaemon daemon(config);
    auto status = daemon.Start();
    if (!status.ok()) {
        KRAKEN_LOG_ERROR("Main", "Sync engine failed to start: {}", status.ToString());
        return 1;
    }

    std::cout << "\nKrakenFS Sync Client is active. Sync Root: "
              << kraken::path_utils::Utf16ToUtf8(config.sync_root_path) << "\n"
              << "Press ENTER to terminate sync daemon...\n";

    std::cin.get();
    daemon.Stop();
    return 0;
}
