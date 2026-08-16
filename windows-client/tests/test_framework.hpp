#pragma once

#include <iostream>
#include <vector>
#include <string>
#include <functional>
#include <chrono>
#include <cmath>
#include <stdexcept>

namespace kraken::test {

struct TestCase {
    std::string suite_name;
    std::string test_name;
    std::function<void()> func;
};

class TestRegistry {
public:
    static TestRegistry& Instance() {
        static TestRegistry reg;
        return reg;
    }

    void Register(std::string suite, std::string name, std::function<void()> func) {
        tests_.push_back({std::move(suite), std::move(name), std::move(func)});
    }

    int RunAll() {
        int passed = 0;
        int failed = 0;
        std::cout << "[==========] Running " << tests_.size() << " tests.\n";
        auto start = std::chrono::high_resolution_clock::now();

        for (const auto& t : tests_) {
            std::cout << "[ RUN      ] " << t.suite_name << "." << t.test_name << "\n";
            try {
                t.func();
                std::cout << "[       OK ] " << t.suite_name << "." << t.test_name << "\n";
                passed++;
            } catch (const std::exception& e) {
                std::cout << "[  FAILED  ] " << t.suite_name << "." << t.test_name << " (" << e.what() << ")\n";
                failed++;
            } catch (...) {
                std::cout << "[  FAILED  ] " << t.suite_name << "." << t.test_name << " (Unknown exception)\n";
                failed++;
            }
        }

        auto dur = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::high_resolution_clock::now() - start).count();
        std::cout << "[==========] " << tests_.size() << " tests ran. (" << dur << " ms total)\n";
        std::cout << "[  PASSED  ] " << passed << " tests.\n";
        if (failed > 0) {
            std::cout << "[  FAILED  ] " << failed << " tests.\n";
            return 1;
        }
        return 0;
    }

private:
    std::vector<TestCase> tests_;
};

struct TestRegistrar {
    TestRegistrar(std::string suite, std::string name, std::function<void()> func) {
        TestRegistry::Instance().Register(std::move(suite), std::move(name), std::move(func));
    }
};

} // namespace kraken::test

#define TEST(suite, name) \
    void test_##suite##_##name(); \
    static ::kraken::test::TestRegistrar reg_##suite##_##name(#suite, #name, test_##suite##_##name); \
    void test_##suite##_##name()

#define EXPECT_TRUE(cond) \
    do { \
        if (!(cond)) throw std::runtime_error(std::string("EXPECT_TRUE failed: ") + #cond + " at " + __FILE__ + ":" + std::to_string(__LINE__)); \
    } while(0)

#define EXPECT_FALSE(cond) \
    do { \
        if (cond) throw std::runtime_error(std::string("EXPECT_FALSE failed: ") + #cond + " at " + __FILE__ + ":" + std::to_string(__LINE__)); \
    } while(0)

#define EXPECT_EQ(a, b) \
    do { \
        if (!((a) == (b))) throw std::runtime_error(std::string("EXPECT_EQ failed: ") + #a + " == " + #b + " at " + __FILE__ + ":" + std::to_string(__LINE__)); \
    } while(0)

#define EXPECT_NE(a, b) \
    do { \
        if ((a) == (b)) throw std::runtime_error(std::string("EXPECT_NE failed: ") + #a + " != " + #b + " at " + __FILE__ + ":" + std::to_string(__LINE__)); \
    } while(0)

#define EXPECT_GE(a, b) \
    do { \
        if (!((a) >= (b))) throw std::runtime_error(std::string("EXPECT_GE failed: ") + #a + " >= " + #b + " at " + __FILE__ + ":" + std::to_string(__LINE__)); \
    } while(0)

#define EXPECT_LE(a, b) \
    do { \
        if (!((a) <= (b))) throw std::runtime_error(std::string("EXPECT_LE failed: ") + #a + " <= " + #b + " at " + __FILE__ + ":" + std::to_string(__LINE__)); \
    } while(0)

#define EXPECT_GT(a, b) \
    do { \
        if (!((a) > (b))) throw std::runtime_error(std::string("EXPECT_GT failed: ") + #a + " > " + #b + " at " + __FILE__ + ":" + std::to_string(__LINE__)); \
    } while(0)

#define EXPECT_LT(a, b) \
    do { \
        if (!((a) < (b))) throw std::runtime_error(std::string("EXPECT_LT failed: ") + #a + " < " + #b + " at " + __FILE__ + ":" + std::to_string(__LINE__)); \
    } while(0)

#define ASSERT_TRUE(cond) EXPECT_TRUE(cond)
#define ASSERT_FALSE(cond) EXPECT_FALSE(cond)
#define ASSERT_EQ(a, b) EXPECT_EQ(a, b)
#define ASSERT_NE(a, b) EXPECT_NE(a, b)
#define ASSERT_GE(a, b) EXPECT_GE(a, b)
#define ASSERT_LE(a, b) EXPECT_LE(a, b)
