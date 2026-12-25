// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Panthuncia. The MIT License: see include/swf/LICENSE.
//
// An SKSE plugin that checks the elected SWF provider in the game, for every version SWF supports. It connects at kPostPostLoad through
// the interface headers alone, subscribes to every event, and makes one write and one report through SWF on an object the engine attaches.
// Once a world has loaded it ends its log with one line, "PASS: ..." or "FAIL: ...". The log is SWFGameClient.log beside SKSE's.
//
// SWF_CLIENT_TIMEOUT_S (default 240) is how long after kDataLoaded the world's events may take.
#include "swf/swf.hpp"

#include <Windows.h>
#include <ShlObj.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <mutex>
#include <string>
#include <utility>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace
{
	struct SKSEInterface
	{
		uint32_t skseVersion;
		uint32_t runtimeVersion;
		uint32_t editorVersion;
		uint32_t isEditor;
		void* (*QueryInterface)(uint32_t id);
		uint32_t (*GetPluginHandle)();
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
		uint32_t interfaceVersion;
		bool (*RegisterListener)(uint32_t listener, const char* sender, void (*handler)(Message*));
	};

	struct PluginInfo
	{
		uint32_t infoVersion;
		const char* name;
		uint32_t version;
	};

	constexpr uint32_t kInterface_Messaging = 5;
	constexpr uint32_t kMessage_PostPostLoad = 1;
	constexpr uint32_t kMessage_DataLoaded = 8;
	constexpr uint32_t kRuntime_1_5_97 = 0x01050610;

	constexpr std::pair<SWF_Caps, const char*> kCaps[] = { { SWF_CAP_HIDDEN, "hidden" }, { SWF_CAP_SWITCH_INDEX, "switch-index" },
		{ SWF_CAP_FADE_RESET, "fade-reset" }, { SWF_CAP_STRUCTURE, "structure" }, { SWF_CAP_SWITCH_STRUCTURAL, "switch-structural" },
		{ SWF_CAP_MOVES, "moves" }, { SWF_CAP_FADE_CALLS, "fade-calls" }, { SWF_CAP_NODE_CALLS, "node-calls" },
		{ SWF_CAP_PROPERTY_CALLS, "property-calls" }, { SWF_CAP_GEOMETRY_CALLS, "geometry-calls" }, { SWF_CAP_MATERIAL_CALLS, "material-calls" },
		{ SWF_CAP_ACTOR_CALLS, "actor-calls" }, { SWF_CAP_DECAL_CALLS, "decal-calls" }, { SWF_CAP_LOD_SEGMENT_CALLS, "lod-segment-calls" },
		{ SWF_CAP_TREE_LOD_CALLS, "tree-lod-calls" }, { SWF_CAP_TREE_ANIM_CALLS, "tree-anim-calls" }, { SWF_CAP_EFFECT_CALLS, "effect-calls" },
		{ SWF_CAP_CELL_PLACEMENT_CALLS, "cell-placement-calls" }, { SWF_CAP_ALWAYS_RENDER, "always-render" }, { SWF_CAP_LOADED_3D, "loaded-3d" },
		{ SWF_CAP_SWITCH_CHILD_CALLS, "switch-child-calls" } };

	// Events every loaded world makes, however it is drawn.
	constexpr std::pair<uint32_t, const char*> kExpected[] = { { SWF_EVENT_HIDDEN, "hidden" }, { SWF_EVENT_CHILD_ATTACHED, "child attached" },
		{ SWF_EVENT_CHILD_DETACHED, "child detached" }, { SWF_EVENT_MOVED, "moved" }, { SWF_EVENT_3D_LOADED, "3D loaded" },
		{ SWF_EVENT_CALL(SWF_HOOK_PROPERTY_SET_FLAGS), "SetFlags" }, { SWF_EVENT_CALL(SWF_HOOK_OBJECT_UPDATE), "NiAVObject::Update" },
		{ SWF_EVENT_CALL(SWF_HOOK_PARTICLES_JOB), "particles job" }, { SWF_EVENT_CALL(SWF_HOOK_ADD_LIGHT), "AddLight" } };

	constexpr size_t kHiddenFlags = 0xF4;  // NiAVObject::flags, on every version

	swf::Api g_api;
	std::string g_failures;  // set before the world loads, by SKSE's messages
	std::atomic<uint64_t> g_events[SWF_EVENT_CALL(SWF_HOOK_COUNT)];
	std::atomic<uint32_t> g_badHeaders, g_badScratch, g_removedRan;
	enum : uint32_t { kNotSubscribed, kNotTried, kRunning, kRight, kWrong };
	std::atomic<uint32_t> g_writeState{ kNotSubscribed };
	thread_local bool t_writing = false;
	thread_local uint32_t t_sceneWrites = 0, t_written = 0;

	void Log(const char* format, ...)
	{
		static std::mutex mutex;
		static FILE* const file = [] {
			wchar_t exe[MAX_PATH]{};
			GetModuleFileNameW(nullptr, exe, MAX_PATH);
			std::wstring galaxy(exe);
			galaxy = galaxy.substr(0, galaxy.find_last_of(L'\\') + 1) + L"Galaxy64.dll";
			const bool gog = GetFileAttributesW(galaxy.c_str()) != INVALID_FILE_ATTRIBUTES;
			PWSTR documents = nullptr;
			if (FAILED(SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_DEFAULT, nullptr, &documents)))
				return static_cast<FILE*>(nullptr);
			std::wstring path(documents);
			CoTaskMemFree(documents);
			path += gog ? L"\\My Games\\Skyrim Special Edition GOG\\SKSE\\" : L"\\My Games\\Skyrim Special Edition\\SKSE\\";
			return _wfsopen((path + L"SWFGameClient.log").c_str(), L"w", _SH_DENYWR);
		}();
		if (!file)
			return;
		std::lock_guard lock(mutex);
		va_list args;
		va_start(args, format);
		std::vfprintf(file, format, args);
		va_end(args);
		std::fputc('\n', file);
		std::fflush(file);
	}

	void Fail(const std::string& what)
	{
		g_failures += (g_failures.empty() ? "" : "; ") + what;
	}

	// Hides or shows an object the engine just attached and puts it back, then reports a write, and counts what comes back on this thread.
	void TryWrites(void* object)
	{
		uint32_t expected = kNotTried;
		if (!g_writeState.compare_exchange_strong(expected, kRunning))
			return;
		const auto& flags = *reinterpret_cast<const volatile uint32_t*>(static_cast<const char*>(object) + kHiddenFlags);
		const bool hidden = flags & 1;
		t_writing = true;
		bool ok = g_api.SetHidden(object, !hidden) == SWF_OK && (flags & 1) == (hidden ? 0u : 1u);
		ok &= g_api.SetHidden(object, hidden) == SWF_OK && (flags & 1) == (hidden ? 1u : 0u);
		ok &= t_sceneWrites == 4;                                                                  // PRE and POST, twice
		ok &= g_api.SetHidden(object, hidden) == SWF_OK && t_sceneWrites == 4;                     // no change, no event
		ok &= g_api.NotifyWritten(object, SWF_FIELD_TRANSFORM) == SWF_OK && t_written == 1;
		t_writing = false;
		g_writeState = ok ? kRight : kWrong;
	}

	void OnEvent(const SWF_EventHeader* header, uintptr_t* scratch, void* user)
	{
		const auto id = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(user));
		if (header->id != id || header->size < sizeof(SWF_EventHeader) || header->threadId != GetCurrentThreadId())
			++g_badHeaders;
		// A call's POST has its PRE's sequence number and scratch words.
		if (id >= SWF_EVENT_CALL_BASE) {
			if (header->phase == SWF_PHASE_PRE)
				scratch[0] = static_cast<uintptr_t>(header->sequence);
			else if (scratch[0] != static_cast<uintptr_t>(header->sequence))
				++g_badScratch;
		}
		g_events[id].fetch_add(1, std::memory_order_relaxed);
		if (t_writing) {
			t_sceneWrites += id == SWF_EVENT_SCENE_WRITE;
			t_written += id == SWF_EVENT_WRITTEN;
		} else if (id == SWF_EVENT_CHILD_ATTACHED && g_writeState.load(std::memory_order_relaxed) == kNotTried) {
			if (void* child = reinterpret_cast<const SWF_ChildEvent*>(header)->child)
				TryWrites(child);
		}
	}

	int32_t OnShow(const SWF_EventHeader*, void*)
	{
		return 0;
	}

	uint32_t ActiveProviders()
	{
		HMODULE modules[1024];
		DWORD needed = 0;
		uint32_t active = 0;
		if (EnumProcessModules(GetCurrentProcess(), modules, sizeof(modules), &needed))
			for (size_t i = 0; i < needed / sizeof(HMODULE) && i < std::size(modules); ++i) {
				FARPROC candidate = GetProcAddress(modules[i], SWF_CANDIDATE_EXPORT);
				if (!candidate)
					candidate = GetProcAddress(modules[i], "SWF_Candidate_v1");  // a copy of ABI major 1; the fields read here are at the same places
				if (!candidate)
					continue;
				if (const SWF_CandidateInfo* info = reinterpret_cast<SWF_CandidateFn>(candidate)()) {
					const bool isActive = info->GetState() == SWF_STATE_ACTIVE;
					Log("candidate %s %s, abi major %u%s", info->hostName, swf::VersionString(info->implVersion).c_str(), info->abiMajor,
						isActive ? " (provider)" : "");
					active += isActive;
				}
			}
		return active;
	}

	void Connect()
	{
		const uint32_t active = ActiveProviders();
		if (active != 1)
			Fail(std::to_string(active) + " active providers");
		g_api = swf::Api::Connect();
		if (!g_api)
			return Fail("no provider");
		const auto info = g_api.ProviderInfo();
		if (!info)
			return Fail("GetProviderInfo failed");
		Log("connected to %s %s, abi %u.%u, %u candidates, caps %#llx", info->hostName, swf::VersionString(info->implVersion).c_str(), info->abiMajor,
			info->abiMinor, info->candidateCount, static_cast<unsigned long long>(info->caps));
		for (const auto& [cap, name] : kCaps)
			if (!g_api.Has(cap))
				Fail(std::string("no ") + name);
		if (SWF_Connect(SWF_ABI_MINOR + 1000))
			Fail("connected to an ABI newer than the provider's");

		const SWF_Api* api = g_api.Raw();
		auto subscribe = [&](uint32_t id, uint32_t phases) {
			SWF_Subscription subscription = 0;
			if (api->Subscribe(id, phases, 0, &OnEvent, reinterpret_cast<void*>(static_cast<uintptr_t>(id)), &subscription) != SWF_OK)
				Fail("event " + std::to_string(id) + " refused");
		};
		for (uint32_t id = SWF_EVENT_WRITTEN; id <= SWF_EVENT_MULTIBOUND_MOVED; ++id)
			subscribe(id, id == SWF_EVENT_SCENE_WRITE ? SWF_PHASE_PRE | SWF_PHASE_POST : SWF_PHASE_POST);
		for (uint32_t hook = 1; hook < SWF_HOOK_COUNT; ++hook)
			subscribe(SWF_EVENT_CALL(hook), SWF_PHASE_PRE | SWF_PHASE_POST);

		SWF_Subscription subscription = 0;
		if (api->AddFilter(SWF_FILTER_SHOW, 0, &OnShow, nullptr, &subscription) != SWF_OK)
			Fail("the show filter was refused");
		if (api->Subscribe(SWF_EVENT_CALL(SWF_HOOK_COUNT) + 100, SWF_PHASE_POST, 0, &OnEvent, nullptr, &subscription) == SWF_OK)
			Fail("an unknown event was accepted");
		if (g_api.Subscribe<SWF_EVENT_WRITTEN>(SWF_PHASE_POST, 0, [](const SWF_WrittenEvent&) { ++g_removedRan; }, &subscription) != SWF_OK ||
			g_api.Unsubscribe(subscription) != SWF_OK || g_api.Unsubscribe(subscription) == SWF_OK)
			Fail("Unsubscribe is wrong");
		if (!g_api.SiteCount(SWF_EVENT_HIDDEN))
			Fail("no hidden sites");
		g_writeState = kNotTried;
	}

	std::string Missing()
	{
		std::string missing;
		for (const auto& [id, name] : kExpected)
			if (!g_events[id].load(std::memory_order_relaxed))
				missing += (missing.empty() ? "" : ", ") + std::string(name);
		return missing;
	}

	void Report()
	{
		std::string never;
		uint32_t seen = 0;
		uint64_t total = 0;
		for (uint32_t id = 1; id < std::size(g_events); ++id) {
			const uint64_t count = g_events[id];
			total += count;
			seen += count != 0;
			if (!count && (id <= SWF_EVENT_MULTIBOUND_MOVED || id > SWF_EVENT_CALL_BASE))
				never += (never.empty() ? "" : " ") + (id < SWF_EVENT_CALL_BASE ? "e" + std::to_string(id) : std::to_string(id - SWF_EVENT_CALL_BASE));
		}
		Log("%llu events, %u kinds; not seen (e: event, else hook): %s", static_cast<unsigned long long>(total), seen, never.c_str());

		if (const std::string missing = Missing(); !missing.empty())
			Fail("never fired: " + missing);
		if (g_badHeaders)
			Fail(std::to_string(g_badHeaders) + " wrong event headers");
		if (g_badScratch)
			Fail(std::to_string(g_badScratch) + " calls lost their scratch words");
		if (g_removedRan)
			Fail("a removed subscription ran");
		if (g_writeState != kRight)
			Fail(g_writeState <= kNotTried ? "no write was tried" : "Write or NotifyWritten is wrong");
		const uint32_t rewritten = g_api.CheckIntegrity([](const SWF_IntegrityEntry& entry) {
			Log("patch of %s at +%#x rewritten, leads into %s", entry.family ? entry.family : "?", entry.offset, entry.module ? entry.module : "?");
		});
		if (ActiveProviders() != 1)
			Fail("not one active provider");

		if (g_failures.empty())
			Log("PASS: every family installed, every check right, %u patches rewritten by others", rewritten);
		else
			Log("FAIL: %s", g_failures.c_str());
	}

	DWORD WINAPI WaitForWorld(void*)
	{
		char text[16]{};
		const DWORD length = GetEnvironmentVariableA("SWF_CLIENT_TIMEOUT_S", text, sizeof(text));
		const int seconds = length && length < sizeof(text) ? std::atoi(text) : 240;
		for (int i = 0; i < seconds && !Missing().empty(); ++i)
			Sleep(1000);
		Sleep(10000);  // some more of the world, for the counts
		Report();
		return 0;
	}

	void OnMessage(SKSEMessagingInterface::Message* message)
	{
		if (!message)
			return;
		if (message->type == kMessage_PostPostLoad) {
			Connect();
			if (!g_api)
				Log("FAIL: %s", g_failures.c_str());
		}
		if (message->type == kMessage_DataLoaded && g_api)
			if (const HANDLE thread = CreateThread(nullptr, 0, &WaitForWorld, nullptr, 0, nullptr))
				CloseHandle(thread);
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

// No structs used, any AE version: as the standalone plugin's (plugin/Plugin.cpp).
extern "C" __declspec(dllexport) constinit SKSEPluginVersionData SKSEPlugin_Version{ 1, 1, "SWFGameClient", "", "", 1 << 0, 1 << 1, {}, 0 };

extern "C" __declspec(dllexport) bool SKSEPlugin_Query(const SKSEInterface* skse, PluginInfo* info)
{
	info->infoVersion = 1;
	info->name = SKSEPlugin_Version.name;
	info->version = SKSEPlugin_Version.pluginVersion;
	return !skse->isEditor && skse->runtimeVersion == kRuntime_1_5_97;
}

extern "C" __declspec(dllexport) bool SKSEPlugin_Load(const SKSEInterface* skse)
{
	if (!skse || skse->isEditor)
		return false;
	Log("runtime %#x, SKSE %#x", skse->runtimeVersion, skse->skseVersion);
	auto* messaging = static_cast<SKSEMessagingInterface*>(skse->QueryInterface(kInterface_Messaging));
	return messaging && messaging->RegisterListener(skse->GetPluginHandle(), "SKSE", &OnMessage);
}
