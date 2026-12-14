#include "test_harness.h"

int main() {
    runCatalogTests();
    runPathUtilsTests();
    runManifestTests();
    runBuildPlanTests();

    std::cout << "Installer Unit Tests: " << gTestCtx().passed << " passed, "
              << gTestCtx().failed << " failed.\n";
    return gTestCtx().failed == 0 ? 0 : 1;
}
