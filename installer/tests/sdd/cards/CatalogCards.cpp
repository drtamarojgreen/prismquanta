#include "sdd.h"
#include "catalog/ProjectCatalog.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <string>
#include <vector>

namespace {

std::string toLowerStr(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

} // namespace

SDD_CARD(catalog_summary) {
    const auto& projects = pq::catalog::allProjects();
    std::set<std::string> uniqueIds;
    std::set<std::string> uniqueBins;
    int duplicateBins = 0;
    int winSupported = 0;
    int linuxSupported = 0;
    std::vector<std::string> sorrelEntries;

    for (const auto& p : projects) {
        uniqueIds.insert(p.id);
        if (pq::catalog::isProjectSupportedOnHost(p, pq::platform::HostOs::Windows)) {
            ++winSupported;
        }
        if (pq::catalog::isProjectSupportedOnHost(p, pq::platform::HostOs::Linux)) {
            ++linuxSupported;
        }
        for (const auto& t : p.targets) {
            if (!uniqueBins.insert(t.installName).second) {
                ++duplicateBins;
            }
            if (toLowerStr(t.installName).find("sorrel") != std::string::npos) {
                sorrelEntries.push_back(p.id + ":" + t.installName);
            }
        }
    }
    std::sort(sorrelEntries.begin(), sorrelEntries.end());

    ctx.actual("ProjectCount", projects.size());
    ctx.actual("UniqueProjectIds", uniqueIds.size());
    ctx.actual("DuplicateBinaryCount", duplicateBins);
    ctx.actual("WindowsSupportedCount", winSupported);
    ctx.actual("LinuxSupportedCount", linuxSupported);
    ctx.actual("SorrelBinaries", Sorrel::Sdd::joinList(sorrelEntries));
}

SDD_CARD(catalog_project_contract) {
    const std::string projectId = ctx.given("ProjectId");
    const auto* proj = pq::catalog::findProjectById(projectId);
    if (!proj) {
        ctx.actual("Found", false);
        ctx.actual("PlatformBadge", "");
        ctx.actual("TargetBinaries", "");
        ctx.actual("HasSorrel", false);
        return;
    }

    std::vector<std::string> names;
    bool hasSorrel = false;
    for (const auto& t : proj->targets) {
        names.push_back(t.installName);
        if (toLowerStr(t.installName).find("sorrel") != std::string::npos) {
            hasSorrel = true;
        }
    }

    ctx.actual("Found", true);
    ctx.actual("PlatformBadge", pq::catalog::platformBadge(proj->platform));
    ctx.actual("TargetBinaries", Sorrel::Sdd::joinList(names));
    ctx.actual("HasSorrel", hasSorrel);
}

SDD_CARD(catalog_project_assets) {
    const std::string projectId = ctx.given("ProjectId");
    const auto* proj = pq::catalog::findProjectById(projectId);
    if (!proj) {
        ctx.actual("AssetCount", 0);
        ctx.actual("DestPaths", "");
        ctx.actual("ExtraHomePaths", "");
        return;
    }

    std::vector<std::string> dests;
    std::vector<std::string> extras;
    for (const auto& a : proj->assets) {
        dests.push_back(a.destShareRelPath);
        if (!a.extraHomeRelPath.empty()) {
            extras.push_back(a.extraHomeRelPath);
        }
    }

    ctx.actual("AssetCount", proj->assets.size());
    ctx.actual("DestPaths", Sorrel::Sdd::joinList(dests));
    ctx.actual("ExtraHomePaths", Sorrel::Sdd::joinList(extras));
}

SDD_CARD(catalog_target_link_flags) {
    const std::string projectId = ctx.given("ProjectId");
    const std::string binaryName = ctx.given("BinaryName");
    const std::string osName = ctx.given("Os");
    const auto* proj = pq::catalog::findProjectById(projectId);
    if (!proj) {
        ctx.actual("Found", false);
        ctx.actual("LinkLibs", "");
        return;
    }

    for (const auto& t : proj->targets) {
        if (t.installName == binaryName) {
            const auto& libs = (osName == "windows") ? t.linkLibsWindows : t.linkLibsLinux;
            ctx.actual("Found", true);
            ctx.actual("LinkLibs", Sorrel::Sdd::joinList(libs));
            return;
        }
    }
    ctx.actual("Found", false);
    ctx.actual("LinkLibs", "");
}

SDD_CARD(catalog_repo_urls_valid) {
    const auto& projects = pq::catalog::allProjects();
    int withHttpsGitUrl = 0;
    const std::string expectedPrefix = "https://github.com/drtamarojgreen/";
    const std::string expectedSuffix = ".git";
    for (const auto& p : projects) {
        if (p.repoUrl.rfind(expectedPrefix, 0) == 0 &&
            p.repoUrl.size() > expectedSuffix.size() &&
            p.repoUrl.compare(p.repoUrl.size() - expectedSuffix.size(), expectedSuffix.size(), expectedSuffix) == 0) {
            ++withHttpsGitUrl;
        }
    }
    ctx.actual("ProjectCount", projects.size());
    ctx.actual("ValidGitUrlCount", withHttpsGitUrl);
}
