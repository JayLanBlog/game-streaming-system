/**
 * @file test_main.cpp
 * @brief 测试入口 - 包含 main() 函数
 */

#include "test_framework.h"

int main() {
    printf("=== Game Stream Mobile Test Suite ===\n\n");
    return gamestream::test::TestRunner::instance().run_all();
}
