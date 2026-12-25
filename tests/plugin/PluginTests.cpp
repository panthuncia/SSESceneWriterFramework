// swf_plugin_tests <SceneWriterFramework.dll>: whether SKSE would load the standalone plugin on each game version SWF has tables for.
// The rules are those of SKSE's PluginManager.cpp (CheckPluginCompatibility).
#include "swf/swf.h"

#include <Windows.h>

#include <cstdint>
#include <cstdio>

namespace
{
	constexpr uint32_t ExeVersion(uint32_t major, uint32_t minor, uint32_t build, uint32_t store = 0)
	{
		return (major << 24) | (minor << 16) | (build << 4) | store;
	}

	struct VersionData
	{
		uint32_t dataVersion;
		uint32_t pluginVersion;
		char name[256];
		char author[256];
		char supportEmail[252];
		uint32_t versionIndependenceEx;
		uint32_t versionIndependence;
		uint32_t compatibleVersions[16];
		uint32_t seVersionRequired;
	};

	struct Interface
	{
		uint32_t skseVersion;
		uint32_t runtimeVersion;
		uint32_t editorVersion;
		uint32_t isEditor;
	};

	struct PluginInfo
	{
		uint32_t infoVersion;
		const char* name;
		uint32_t version;
	};

	constexpr uint32_t kAddressLibrary = 1 << 0, kSignatures = 1 << 1, kStructsPost629 = 1 << 2, kNoStructUse = 1 << 0;

	bool LoadsOn(const VersionData& data, uint32_t runtime)
	{
		if (!data.dataVersion || !data.name[0] || data.seVersionRequired || (data.versionIndependence & ~(kAddressLibrary | kSignatures | kStructsPost629)))
			return false;
		if (data.versionIndependence & (kAddressLibrary | kSignatures))
			return (data.versionIndependence & kStructsPost629) || (data.versionIndependenceEx & kNoStructUse);
		for (const uint32_t version : data.compatibleVersions) {
			if (!version)
				break;
			if (version == runtime)
				return true;
		}
		return false;
	}
}

int main(int argc, char** argv)
{
	const HMODULE plugin = argc == 2 ? LoadLibraryA(argv[1]) : nullptr;
	if (!plugin) {
		std::printf("usage: swf_plugin_tests <SceneWriterFramework.dll>\n");
		return 2;
	}
	int failed = 0;
	auto check = [&](bool ok, const char* what) {
		std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
		failed += ok ? 0 : 1;
	};

	const auto* data = reinterpret_cast<const VersionData*>(GetProcAddress(plugin, "SKSEPlugin_Version"));
	check(data && LoadsOn(*data, ExeVersion(1, 6, 1170)), "loads on 1.6.1170");
	check(data && LoadsOn(*data, ExeVersion(1, 7, 104)), "loads on 1.7.104");
	check(data && LoadsOn(*data, ExeVersion(1, 6, 1179, 1)), "loads on 1.6.1179 (GOG)");

	using Query = bool (*)(const Interface*, PluginInfo*);
	const auto query = reinterpret_cast<Query>(GetProcAddress(plugin, "SKSEPlugin_Query"));
	const Interface se{ 0, ExeVersion(1, 5, 97), 0, 0 };
	PluginInfo info{};
	check(query && query(&se, &info) && info.infoVersion == 1 && info.name && info.name[0], "loads on 1.5.97");
	check(GetProcAddress(plugin, "SKSEPlugin_Load") != nullptr, "exports SKSEPlugin_Load");
	check(GetProcAddress(plugin, SWF_CANDIDATE_EXPORT) != nullptr, "is a candidate");
	check(GetProcAddress(plugin, "SWF_Candidate_v1") != nullptr, "is a candidate for copies of ABI major 1");
	return failed ? 1 : 0;
}
