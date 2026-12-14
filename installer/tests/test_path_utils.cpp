#include "test_harness.h"
#include "platform/Platform.h"

void runPathUtilsTests() {
    using namespace pq::platform;

    // Default bin dir ends with .quanta/bin
    std::string defBin = normalizePathForCompare(defaultBinDir(), true);
    CHECK(defBin.size() >= 11);
    CHECK(defBin.rfind(".quanta/bin") == defBin.size() - 11);

    // Windows-style PATH checks (case-insensitive, backslash/slash normalization, trailing slash)
    std::string winPath = R"(C:\Windows\System32;C:\Users\Alice\.quanta\bin\;C:\Tools)";
    CHECK(pathListContains(winPath, R"(c:\users\alice\.quanta\bin)", ';', true));
    CHECK(pathListContains(winPath, "C:/Users/Alice/.quanta/bin", ';', true));
    CHECK(!pathListContains(winPath, R"(C:\Users\Bob\.quanta\bin)", ';', true));

    // Append checks first and does not duplicate
    bool already = false;
    std::string same = appendToPathList(winPath, R"(c:\users\alice\.quanta\bin)", ';', true, already);
    CHECK(already);
    CHECK_EQ(same, winPath);

    std::string added = appendToPathList(R"(C:\Windows;C:\Tools)", R"(C:\Users\Alice\.quanta\bin)", ';', true, already);
    CHECK(!already);
    CHECK(pathListContains(added, R"(C:\Users\Alice\.quanta\bin)", ';', true));

    bool changed = false;
    std::string removed = removeFromPathList(added, R"(c:\users\alice\.quanta\bin\)", ';', true, changed);
    CHECK(changed);
    CHECK(!pathListContains(removed, R"(C:\Users\Alice\.quanta\bin)", ';', true));

    // POSIX shell profile block idempotency and manual PATH detection
    std::string rc = "# Existing bashrc\nexport EDITOR=vim\n";
    bool profAlready = false;
    std::string rc1 = upsertPosixProfileBlock(rc, "/home/user/.quanta/bin", profAlready);
    CHECK(!profAlready);
    CHECK(rc1.find("# >>> PrismQuanta installer >>>") != std::string::npos);

    std::string rc2 = upsertPosixProfileBlock(rc1, "/home/user/.quanta/bin", profAlready);
    CHECK(profAlready);
    CHECK_EQ(rc2, rc1);

    // Pre-existing manual export is detected without adding a duplicate block
    std::string manualRc = "export PATH=\"/home/user/.quanta/bin:$PATH\"\n";
    std::string rc3 = upsertPosixProfileBlock(manualRc, "/home/user/.quanta/bin", profAlready);
    CHECK(profAlready);
    CHECK_EQ(rc3, manualRc);

    bool profChanged = false;
    std::string rcCleaned = removePosixProfileBlock(rc1, profChanged);
    CHECK(profChanged);
    CHECK(rcCleaned.find("# >>> PrismQuanta installer >>>") == std::string::npos);
    CHECK(rcCleaned.find("export EDITOR=vim") != std::string::npos);
}
