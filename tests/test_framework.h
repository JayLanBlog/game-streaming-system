/**
 * @file test_framework.h
 * @brief 简单测试框架 - 不依赖 gtest
 *
 * 提供轻量级的测试注册、运行和断言宏，
 * 支持自动注册测试用例并汇总结果。
 */

#pragma once

#include <cstdio>
#include <cstring>
#include <vector>
#include <string>

namespace gamestream {
namespace test {

struct TestResult {
    const char* name;
    bool passed;
    std::string message;
};

class TestRunner {
public:
    // Meyers 单例模式：C++11 标准保证局部 static 变量的初始化是线程安全的，
    // 因此此处无需额外加锁即可在多线程环境下安全使用。
    static TestRunner& instance() {
        static TestRunner runner;
        return runner;
    }

    void register_test(const char* name, bool (*func)()) {
        tests_.push_back({name, func});
    }

    int run_all() {
        int passed = 0, failed = 0;
        for (auto& t : tests_) {
            bool result = t.func();
            if (result) { passed++; printf("  [PASS] %s\n", t.name); }
            else { failed++; printf("  [FAIL] %s\n", t.name); }
        }
        printf("\n=== Results: %d passed, %d failed, %d total ===\n", passed, failed, (int)tests_.size());
        return failed;
    }

private:
    struct TestEntry { const char* name; bool (*func)(); };
    std::vector<TestEntry> tests_;
};

struct TestRegistrar {
    TestRegistrar(const char* name, bool (*func)()) {
        TestRunner::instance().register_test(name, func);
    }
};

#define TEST_CASE(name) \
    static bool test_##name(); \
    static gamestream::test::TestRegistrar reg_##name(#name, test_##name); \
    static bool test_##name()

#define ASSERT_TRUE(cond) do { if (!(cond)) { printf("    ASSERT_TRUE failed at %s:%d: %s\n", __FILE__, __LINE__, #cond); return false; } } while(0)
#define ASSERT_FALSE(cond) ASSERT_TRUE(!(cond))
#define ASSERT_EQ(a, b) do { if ((a) != (b)) { printf("    ASSERT_EQ failed at %s:%d: %s != %s\n", __FILE__, __LINE__, #a, #b); return false; } } while(0)
#define ASSERT_NE(a, b) do { if ((a) == (b)) { printf("    ASSERT_NE failed at %s:%d\n", __FILE__, __LINE__); return false; } } while(0)
#define ASSERT_GT(a, b) do { if (!((a) > (b))) { printf("    ASSERT_GT failed at %s:%d\n", __FILE__, __LINE__); return false; } } while(0)
#define ASSERT_GE(a, b) do { if (!((a) >= (b))) { printf("    ASSERT_GE failed at %s:%d\n", __FILE__, __LINE__); return false; } } while(0)
#define ASSERT_LT(a, b) do { if (!((a) < (b))) { printf("    ASSERT_LT failed at %s:%d\n", __FILE__, __LINE__); return false; } } while(0)
#define ASSERT_LE(a, b) do { if (!((a) <= (b))) { printf("    ASSERT_LE failed at %s:%d\n", __FILE__, __LINE__); return false; } } while(0)

} // namespace test
} // namespace gamestream
