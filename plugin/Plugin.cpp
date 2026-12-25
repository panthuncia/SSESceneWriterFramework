// Standalone SceneWriterFramework.dll: an SKSE plugin whose only job is to be a candidate
// and to run the election at kPostLoad. It declares the few SKSE structs it needs itself
// (SKSE PluginAPI.h layouts) so the plugin does not depend on CommonLib.
#include "core/Election.h"
#include "core/Log.h"
#include "swf/swf.hpp"
#include "swf/swf_embed.h"

#include <cstdint>
#include <format>
#include <string>

namespace
{
	using PluginHandle = uint32_t;

	struct SKSEInterface
	{
		uint32_t skseVersion;
		uint32_t runtimeVersion;
		uint32_t editorVersion;
		uint32_t isEditor;
		void* (*QueryInterface)(uint32_t id);
		PluginHandle (*GetPluginHandle)();
		uint32_t (*GetReleaseIndex)();
	};

	struct SKSEMessagingInterface
	{
		struct Message
		{
			const char* sender;
			uint32_t type;
			uint32_t dataLen;
			void* data;
		};
		using EventCallback = void (*)(Message* msg);

		uint32_t interfaceVersion;
		bool (*RegisterListener)(PluginHandle listener, const char* sender, EventCallback handler);
		bool (*Dispatch)(PluginHandle sender, uint32_t messageType, void* data, uint32_t dataLen, const char* receiver);
		void* (*GetEventDispatcher)(uint32_t dispatcherId);
	};

	struct PluginInfo
	{
		uint32_t infoVersion;
		const char* name;
		uint32_t version;
	};

	constexpr uint32_t kInterface_Messaging = 5;
	constexpr uint32_t kMessage_PostLoad = 0;
	constexpr uint32_t kMessage_DataLoaded = 8;

	constexpr uint32_t MakeExeVersion(uint32_t major, uint32_t minor, uint32_t build)
	{
		return ((major & 0xFF) << 24) | ((minor & 0xFF) << 16) | ((build & 0xFFF) << 4);
	}

	uint32_t g_gameVersion = 0;  // SKSE's packed form

	/// One line with all that decides how this copy runs: the game, the provider and its hook families.
	void LogSummary()
	{
		namespace election = swf::election;
		const std::string game = std::format("Skyrim {}.{}.{} (runtime {:#x})", g_gameVersion >> 24, (g_gameVersion >> 16) & 0xFF,
			(g_gameVersion >> 4) & 0xFFF, election::RunningRuntime());
		const auto candidates = election::FindCandidates();
		const size_t active = election::detail::Find(candidates, SWF_STATE_ACTIVE);
		if (active == election::ElectionReport::npos) {
			swf::log::Error("summary: {}; no provider", game);
			return;
		}
		const SWF_CandidateInfo& provider = candidates[active].info;
		const std::string name = std::format("{} {}", provider.hostName, swf::VersionString(provider.implVersion));
		if (const swf::Api api = swf::Api::Connect())
			swf::log::Info("summary: {}; provider {}; caps {:#x}", game, name, api.Caps());
		else
			swf::log::Error("summary: {}; provider {}, which serves ABI {} to {} and not this copy's {}.{}", game, name, provider.abiOldestMajor,
				provider.abiMajor, SWF_ABI_MAJOR, SWF_ABI_MINOR);
	}

	void OnMessage(SKSEMessagingInterface::Message* message)
	{
		if (!message)
			return;
		if (message->type == kMessage_PostLoad) {
			SWF_Embed_OnPostLoad();
			LogSummary();
		}
		// Every plugin has installed by now: SWF's patches that another rewrote since are logged, with the module (whichever
		// copy is the provider checks; a host that embeds SWF may call it again).
		if (message->type == kMessage_DataLoaded)
			if (const SWF_Api* api = SWF_Connect(SWF_ABI_MINOR))
				api->CheckIntegrity(nullptr, nullptr);
	}
}

struct SKSEPluginVersionData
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
static_assert(sizeof(SKSEPluginVersionData) == 0x350);

extern "C" __declspec(dllexport) constinit SKSEPluginVersionData SKSEPlugin_Version{
	1,
	(SWF_VERSION_MAJOR << 24) | (SWF_VERSION_MINOR << 16) | (SWF_VERSION_PATCH << 4),
	"SceneWriterFramework",
	"Panthuncia",
	"",
	1 << 0,  // kVersionIndependentEx_NoStructUse
	// kVersionIndependent_Signatures: SKSE loads the plugin on every AE version, and the election refuses a game version without
	// tables. Every site's bytes are checked before it is patched. The Address Library flag would make SKSE refuse the plugin
	// without that library, which the store families do not need.
	1 << 1,
	{},
	0,
};

// SE 1.5.97's SKSE asks through SKSEPlugin_Query instead of reading SKSEPlugin_Version.
extern "C" __declspec(dllexport) bool SKSEPlugin_Query(const SKSEInterface* skse, PluginInfo* info)
{
	if (!skse || !info || skse->isEditor)
		return false;
	info->infoVersion = 1;
	info->name = SKSEPlugin_Version.name;
	info->version = SKSEPlugin_Version.pluginVersion;
	return skse->runtimeVersion == MakeExeVersion(1, 5, 97);
}

extern "C" __declspec(dllexport) bool SKSEPlugin_Load(const SKSEInterface* skse)
{
	if (!skse || skse->isEditor)
		return false;
	g_gameVersion = skse->runtimeVersion;
	auto* messaging = static_cast<SKSEMessagingInterface*>(skse->QueryInterface(kInterface_Messaging));
	if (!messaging || !messaging->RegisterListener(skse->GetPluginHandle(), "SKSE", &OnMessage)) {
		swf::log::Error("standalone plugin: SKSE messaging unavailable");
		return false;
	}
	swf::log::Info("standalone plugin loaded");
	return true;
}
