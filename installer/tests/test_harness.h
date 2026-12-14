#pragma once

#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

struct TestContext {
    int passed = 0;
    int failed = 0;
};

inline TestContext& gTestCtx() {
    static TestContext ctx;
    return ctx;
}

#define CHECK(expr)                                                                         \
    do {                                                                                    \
        if (expr) {                                                                         \
            gTestCtx().passed++;                                                            \
        } else {                                                                            \
            gTestCtx().failed++;                                                            \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << ": " << #expr << "\n"; \
        }                                                                                   \
    } while (0)

#define CHECK_EQ(a, b)                                                                                       \
    do {                                                                                                     \
        auto _a = (a);                                                                                       \
        auto _b = (b);                                                                                       \
        if (_a == _b) {                                                                                      \
            gTestCtx().passed++;                                                                             \
        } else {                                                                                             \
            gTestCtx().failed++;                                                                             \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << ": " << #a << " == " << #b              \
                      << " (got '" << _a << "' vs '" << _b << "')\n";                                        \
        }                                                                                                    \
    } while (0)

void runCatalogTests();
void runPathUtilsTests();
void runManifestTests();
void runBuildPlanTests();
