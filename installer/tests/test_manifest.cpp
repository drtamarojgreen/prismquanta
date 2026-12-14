#include "test_harness.h"
#include "builder/Manifest.h"

void runManifestTests() {
    using namespace pq::builder;

    InstallManifest m;
    m.binDir = "/home/dev/.quanta/bin";
    m.pathModified = true;

    InstalledProjectRecord glia;
    glia.projectId = "quanta_glia";
    glia.installedAt = "2026-12-13T17:55:00";
    glia.binaries = {"glia", "glia_sorrel", "visionlint"};
    glia.shareDir = "/home/dev/.quanta/share/quanta_glia";
    glia.extraFiles = {"/home/dev/.glia/rules.xml"};
    m.projects[glia.projectId] = glia;

    std::string serialized = serializeManifest(m);
    InstallManifest parsed = parseManifest(serialized);

    CHECK_EQ(parsed.binDir, m.binDir);
    CHECK_EQ(parsed.pathModified, true);
    CHECK(parsed.hasProject("quanta_glia"));
    const auto* rec = parsed.findProject("quanta_glia");
    CHECK(rec != nullptr);
    CHECK_EQ(rec->installedAt, "2026-12-13T17:55:00");
    CHECK_EQ(rec->binaries.size(), static_cast<size_t>(3));
    CHECK_EQ(rec->binaries[1], "glia_sorrel");
    CHECK_EQ(rec->shareDir, "/home/dev/.quanta/share/quanta_glia");
    CHECK_EQ(rec->extraFiles.size(), static_cast<size_t>(1));
}
