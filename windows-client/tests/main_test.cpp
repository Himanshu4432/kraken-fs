#include "test_framework.hpp"
#include "kraken/core/logger.hpp"

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    kraken::Logger::Instance().SetLevel(kraken::LogLevel::Warn);
    std::cout << "========================================================\n"
              << " KrakenFS Windows Client - GoogleTest Test Suite\n"
              << "========================================================\n\n";
    return kraken::test::TestRegistry::Instance().RunAll();
}
