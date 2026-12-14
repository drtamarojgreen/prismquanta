#include "test_harness.h"
#include "catalog/ProjectCatalog.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <string>

void runCatalogTests() {
    const auto& projects = pq::catalog::allProjects();
    CHECK_EQ(projects.size(), static_cast<size_t>(19));

    std::set<std::string> projectIds;
    std::set<std::string> binaryNames;
    std::set<std::string> sorrelBinaries;

    int winSupported = 0;
    int linuxSupported = 0;

    for (const auto& p : projects) {
        CHECK(projectIds.insert(p.id).second);
        CHECK(!p.targets.empty());

        if (pq::catalog::isProjectSupportedOnHost(p, pq::platform::HostOs::Windows)) ++winSupported;
        if (pq::catalog::isProjectSupportedOnHost(p, pq::platform::HostOs::Linux)) ++linuxSupported;

        for (const auto& t : p.targets) {
            // Every installed binary name across the entire ecosystem must be unique
            CHECK(binaryNames.insert(t.installName).second);

            std::string lower = t.installName;
            std::transform(lower.begin(), lower.end(), lower.begin(),
                           [](unsigned char c) {
                               return static_cast<char>(std::tolower(c));
                           });
            if (lower.find("sorrel") != std::string::npos) {
                sorrelBinaries.insert(p.id + ":" + t.installName);
            }
        }
    }

    // Strict OS support counts: 15 native Windows, 18 native Linux (4 Linux/POSIX-only, 1 Windows-only)
    CHECK_EQ(winSupported, 15);
    CHECK_EQ(linuxSupported, 18);

    // Strict sorrel rule: ONLY glia_sorrel and lista_sorrel
    CHECK_EQ(sorrelBinaries.size(), static_cast<size_t>(2));
    CHECK(sorrelBinaries.count("quanta_glia:glia_sorrel") == 1);
    CHECK(sorrelBinaries.count("quanta_lista:lista_sorrel") == 1);

    // Verify quanta_ethos and quanta_haba do NOT install sorrel
    const auto* ethos = pq::catalog::findProjectById("quanta_ethos");
    CHECK(ethos != nullptr);
    for (const auto& t : ethos->targets) {
        CHECK(t.installName != "sorrel");
    }
    const auto* haba = pq::catalog::findProjectById("quanta_haba");
    CHECK(haba != nullptr);
    for (const auto& t : haba->targets) {
        CHECK(t.installName != "sorrel");
    }
}
