// Election scenarios, one per process (ctest runs each by name): a provider pins its
// module, so state cannot be reset by unloading.
//
// Hosts: swf_host_a 0.1.0, swf_host_b 0.2.0, swf_host_c 0.2.0, swf_host_d 0.3.0 (late). With the next ABI major: swf_host_e 1.0.0 and
// swf_host_g 0.2.0, which serve this one too, and swf_host_f 1.1.0, which does not. swf_host_v1 is a build of ABI major 1.
#include "swf/swf.h"
#include "swf/swf.hpp"

#include <Windows.h>

#include <bit>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#define CHECK(condition)                                                                       \
	do {                                                                                       \
		if (!(condition)) {                                                                    \
			std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
			std::exit(1);                                                                      \
		}                                                                                      \
	} while (0)

namespace
{
	struct Host
	{
		HMODULE module = nullptr;
		const SWF_Api* (*PostLoad)() = nullptr;
		void (*SetFail)(bool) = nullptr;
		uint32_t (*Installs)() = nullptr;
		uint32_t (*State)() = nullptr;
	};

	template <class T>
	T Export(HMODULE module, const char* name)
	{
		auto proc = reinterpret_cast<T>(GetProcAddress(module, name));
		CHECK(proc != nullptr);
		return proc;
	}

	Host Load(const char* name)
	{
		Host host;
		host.module = LoadLibraryA(name);
		CHECK(host.module != nullptr);
		host.PostLoad = Export<decltype(host.PostLoad)>(host.module, "TestHost_PostLoad");
		host.SetFail = Export<decltype(host.SetFail)>(host.module, "TestHost_SetFail");
		host.Installs = Export<decltype(host.Installs)>(host.module, "TestHost_Installs");
		host.State = Export<decltype(host.State)>(host.module, "TestHost_State");
		return host;
	}

	struct Abc
	{
		Host a = Load("swf_host_a.dll");
		Host b = Load("swf_host_b.dll");
		Host c = Load("swf_host_c.dll");
	};

	std::string TempPath(const char* name)
	{
		char directory[MAX_PATH];
		GetTempPathA(MAX_PATH, directory);
		return std::string(directory) + "swf_test_" + std::to_string(GetCurrentProcessId()) + "_" + name;
	}

	void WriteIni(const char* body)
	{
		const std::string path = TempPath("election.ini");
		FILE* file = nullptr;
		fopen_s(&file, path.c_str(), "w");
		CHECK(file != nullptr);
		std::fprintf(file, "[Election]\n%s\n", body);
		std::fclose(file);
		SetEnvironmentVariableA("SWF_INI_PATH", path.c_str());
	}

	bool Logged(const char* text)
	{
		char path[MAX_PATH];
		CHECK(GetEnvironmentVariableA("SWF_LOG_PATH", path, MAX_PATH));
		std::ifstream file(path);
		const std::string log{ std::istreambuf_iterator<char>(file), {} };
		return log.find(text) != std::string::npos;
	}

	const char* ProviderHost(const SWF_Api* api)
	{
		CHECK(api != nullptr);
		SWF_ProviderInfo info{};
		info.size = sizeof(info);
		CHECK(api->GetProviderInfo(&info) == SWF_OK);
		return info.hostName;
	}

	// Every host returned the same table, and only `winner` installed.
	void ExpectProvider(const Abc& hosts, const Host& winner, const char* winnerName, std::initializer_list<const SWF_Api*> apis)
	{
		for (const SWF_Api* api : apis)
			CHECK(api == *apis.begin());
		CHECK(std::strcmp(ProviderHost(*apis.begin()), winnerName) == 0);
		CHECK(winner.State() == SWF_STATE_ACTIVE);
		CHECK(hosts.a.Installs() + hosts.b.Installs() + hosts.c.Installs() == 1);
		CHECK(winner.Installs() == 1);
	}

	int OrderAbc()
	{
		Abc hosts;
		const SWF_Api* a = hosts.a.PostLoad();
		const SWF_Api* b = hosts.b.PostLoad();
		const SWF_Api* c = hosts.c.PostLoad();
		ExpectProvider(hosts, hosts.b, "swf_host_b.dll", { a, b, c });
		return 0;
	}

	int OrderCba()
	{
		Abc hosts;
		const SWF_Api* c = hosts.c.PostLoad();
		const SWF_Api* b = hosts.b.PostLoad();
		const SWF_Api* a = hosts.a.PostLoad();
		ExpectProvider(hosts, hosts.b, "swf_host_b.dll", { a, b, c });
		return 0;
	}

	int Fallback()
	{
		Abc hosts;
		hosts.b.SetFail(true);
		const SWF_Api* a = hosts.a.PostLoad();
		const SWF_Api* c = hosts.c.PostLoad();
		CHECK(hosts.b.State() == SWF_STATE_FAILED);
		ExpectProvider(hosts, hosts.c, "swf_host_c.dll", { a, c });
		return 0;
	}

	int AllFail()
	{
		Abc hosts;
		hosts.a.SetFail(true);
		hosts.b.SetFail(true);
		hosts.c.SetFail(true);
		CHECK(hosts.a.PostLoad() == nullptr);
		CHECK(hosts.b.PostLoad() == nullptr);
		CHECK(hosts.a.Installs() + hosts.b.Installs() + hosts.c.Installs() == 0);
		return 0;
	}

	int PinHost()
	{
		WriteIni("PinHost=SWF_HOST_A.dll");
		Abc hosts;
		const SWF_Api* c = hosts.c.PostLoad();
		const SWF_Api* a = hosts.a.PostLoad();
		ExpectProvider(hosts, hosts.a, "swf_host_a.dll", { a, c });
		return 0;
	}

	int PinVersion()
	{
		WriteIni("PinVersion=0.1.0");
		Abc hosts;
		const SWF_Api* b = hosts.b.PostLoad();
		ExpectProvider(hosts, hosts.a, "swf_host_a.dll", { b });
		return 0;
	}

	int Disabled()
	{
		WriteIni("Disable=1");
		Abc hosts;
		CHECK(hosts.a.PostLoad() == nullptr);
		CHECK(hosts.b.PostLoad() == nullptr);
		CHECK(hosts.a.Installs() + hosts.b.Installs() + hosts.c.Installs() == 0);
		return 0;
	}

	int UnsupportedRuntime()
	{
		SetEnvironmentVariableA("SWF_RUNTIME_OVERRIDE", "0x8000000000000000");
		Abc hosts;
		CHECK(hosts.a.PostLoad() == nullptr);
		CHECK(hosts.a.Installs() + hosts.b.Installs() + hosts.c.Installs() == 0);
		return 0;
	}

	int LateCandidate()
	{
		Abc hosts;
		const SWF_Api* b = hosts.b.PostLoad();
		const Host d = Load("swf_host_d.dll");
		const SWF_Api* fromD = d.PostLoad();
		CHECK(fromD == b);
		CHECK(d.Installs() == 0);
		CHECK(std::strcmp(ProviderHost(fromD), "swf_host_b.dll") == 0);
		return 0;
	}

	int ClientOnly()
	{
		const HMODULE client = LoadLibraryA("swf_client_only.dll");
		CHECK(client != nullptr);
		const auto connect = Export<const SWF_Api* (*)()>(client, "TestClient_Connect");
		const auto connectFuture = Export<const SWF_Api* (*)()>(client, "TestClient_ConnectFuture");
		Abc hosts;
		CHECK(connect() == nullptr);  // no provider before the election
		const SWF_Api* a = hosts.a.PostLoad();
		CHECK(connect() == a);
		CHECK(connectFuture() == nullptr);  // the provider is older than the client asks
		CHECK(hosts.a.Installs() + hosts.b.Installs() + hosts.c.Installs() == 1);
		return 0;
	}

	struct Client
	{
		HMODULE module = LoadLibraryA("swf_client_only.dll");
		const SWF_Api* (*Connect)() = Export<const SWF_Api* (*)()>(module, "TestClient_Connect");
		const void* (*NextMajor)() = Export<const void* (*)()>(module, "TestClient_ConnectNextMajor");
		SWF_Result (*Why)() = Export<SWF_Result (*)()>(module, "TestClient_Why");
	};

	uint32_t Installs(const Abc& hosts)
	{
		return hosts.a.Installs() + hosts.b.Installs() + hosts.c.Installs();
	}

	// A pinned provider that is older than a host and a client: they get no table, and the host's copy does not hook.
	int OldProviderNewClient()
	{
		WriteIni("PinHost=swf_host_a.dll");
		const Client client;
		CHECK(client.Why() == SWF_E_NOT_READY);
		Abc hosts;
		const Host next = Load("swf_host_e.dll");
		CHECK(next.PostLoad() == nullptr);
		const SWF_Api* a = hosts.a.PostLoad();
		CHECK(a != nullptr && client.Connect() == a && client.Why() == SWF_OK);
		CHECK(next.Installs() == 0 && Installs(hosts) == 1);
		CHECK(client.NextMajor() == nullptr);
		CHECK(Logged("this copy does not hook the engine, because swf_host_a.dll 0.1.0.0"));
		CHECK(Logged("refused a plugin that needs ABI 3.0"));
		return 0;
	}

	// A provider of a newer major serves this one's hosts and clients, from the same hooks.
	int NewProviderOldClient()
	{
		const Client client;
		Abc hosts;
		const Host next = Load("swf_host_e.dll");
		const SWF_Api* a = hosts.a.PostLoad();
		CHECK(std::strcmp(ProviderHost(a), "swf_host_e.dll") == 0);
		CHECK(hosts.b.PostLoad() == a && client.Connect() == a);
		const SWF_Api* newer = next.PostLoad();
		CHECK(newer != nullptr && newer != a && client.NextMajor() == newer);
		CHECK(next.Installs() == 1 && Installs(hosts) == 0);
		return 0;
	}

	// The newest copy no longer serves this major. It is still the one provider, and refuses everyone built for this major.
	int DroppedMajor()
	{
		const Client client;
		Abc hosts;
		const Host next = Load("swf_host_f.dll");
		CHECK(!hosts.a.PostLoad() && !hosts.b.PostLoad());
		CHECK(next.Installs() == 1 && Installs(hosts) == 0);
		CHECK(!client.Connect() && client.Why() == SWF_E_UNSUPPORTED && client.NextMajor());
		CHECK(Logged("election: swf_host_a.dll is built for ABI 2, which swf_host_f.dll does not serve"));
		CHECK(Logged(("refused a plugin that needs ABI " + std::to_string(SWF_ABI_MAJOR) + "." + std::to_string(SWF_ABI_MINOR)).c_str()));
		return 0;
	}

	// Of two copies with one version, the one with the newer ABI wins, whatever its name.
	int TieByAbi()
	{
		Abc hosts;
		const Host next = Load("swf_host_g.dll");
		CHECK(std::strcmp(ProviderHost(hosts.b.PostLoad()), "swf_host_g.dll") == 0);
		CHECK(next.Installs() == 1 && Installs(hosts) == 0);
		return 0;
	}

	// The newest copy is the provider beside one of ABI major 1, whose host is refused.
	void ExpectV1Refused(const Abc& hosts, const Host& old)
	{
		CHECK(hosts.b.Installs() == 1 && Installs(hosts) == 1);
		CHECK(old.Installs() == 0 && old.State() == SWF_STATE_IDLE);
		CHECK(Logged("election: swf_host_v1.dll is built for ABI 1, which swf_host_b.dll does not serve"));
		CHECK(Logged("refused a plugin that needs ABI 1."));
	}

	// The major 1 copy hooks the engine, so no other does.
	void ExpectV1Provider(const Abc& hosts, const Host& old)
	{
		CHECK(old.Installs() == 1 && old.State() == SWF_STATE_ACTIVE && Installs(hosts) == 0);
		CHECK(Logged("this copy does not hook the engine, because swf_host_v1.dll 0.1.0.0"));
	}

	int V1First()
	{
		const Host old = Load("swf_host_v1.dll");
		Abc hosts;
		CHECK(!old.PostLoad());
		CHECK(std::strcmp(ProviderHost(hosts.a.PostLoad()), "swf_host_b.dll") == 0);
		ExpectV1Refused(hosts, old);
		return 0;
	}

	int V1Last()
	{
		Abc hosts;
		const Host old = Load("swf_host_v1.dll");
		CHECK(std::strcmp(ProviderHost(hosts.a.PostLoad()), "swf_host_b.dll") == 0);
		CHECK(!old.PostLoad());
		ExpectV1Refused(hosts, old);
		return 0;
	}

	// It has elected itself before the others are loaded.
	int V1Early()
	{
		const Host old = Load("swf_host_v1.dll");
		CHECK(old.PostLoad() != nullptr);
		Abc hosts;
		CHECK(!hosts.a.PostLoad() && !hosts.b.PostLoad());
		ExpectV1Provider(hosts, old);
		return 0;
	}

	int V1PinnedFirst()
	{
		WriteIni("PinHost=swf_host_v1.dll");
		const Host old = Load("swf_host_v1.dll");
		Abc hosts;
		CHECK(old.PostLoad() != nullptr);
		CHECK(!hosts.a.PostLoad());
		ExpectV1Provider(hosts, old);
		return 0;
	}

	int V1PinnedLast()
	{
		WriteIni("PinHost=swf_host_v1.dll");
		Abc hosts;
		const Host old = Load("swf_host_v1.dll");
		CHECK(!hosts.a.PostLoad());
		CHECK(old.PostLoad() != nullptr);
		ExpectV1Provider(hosts, old);
		return 0;
	}

	// Every newer copy fails, and then the major 1 copy's own election, which tries them again, finds it active.
	int V1Fallback()
	{
		const Host old = Load("swf_host_v1.dll");
		Abc hosts;
		hosts.a.SetFail(true);
		hosts.b.SetFail(true);
		hosts.c.SetFail(true);
		CHECK(!hosts.a.PostLoad());
		CHECK(old.PostLoad() != nullptr);
		ExpectV1Provider(hosts, old);
		return 0;
	}

	struct Seen
	{
		std::vector<int> order;
		std::vector<uint64_t> sequences;
		void* object = nullptr;
		SWF_Fields fields = 0;
	} seen;

	void Record(const SWF_EventHeader* header, uintptr_t* scratch, void* user)
	{
		CHECK(header->id == SWF_EVENT_WRITTEN && header->phase == SWF_PHASE_POST);
		CHECK(header->threadId == GetCurrentThreadId() && *scratch == 0);
		const auto* event = reinterpret_cast<const SWF_WrittenEvent*>(header);
		seen.order.push_back(static_cast<int>(reinterpret_cast<intptr_t>(user)));
		seen.sequences.push_back(header->sequence);
		seen.object = event->object;
		seen.fields = event->fields;
	}

	int Dispatch()
	{
		Abc hosts;
		const SWF_Api* api = hosts.a.PostLoad();
		CHECK(api != nullptr);
		CHECK(api->size >= sizeof(SWF_Api));

		SWF_ProviderInfo info{};
		info.size = sizeof(info);
		CHECK(api->GetProviderInfo(&info) == SWF_OK);
		CHECK(info.candidateCount == 3);
		CHECK(info.implVersion == SWF_MAKE_VERSION(0, 2, 0, 0));
		CHECK(info.size == sizeof(info) && info.hostName != nullptr);

		// A caller with a shorter struct gets what fits.
		SWF_ProviderInfo part{};
		part.size = offsetof(SWF_ProviderInfo, implVersion);
		CHECK(api->GetProviderInfo(&part) == SWF_OK);
		CHECK(part.size == offsetof(SWF_ProviderInfo, implVersion) && part.abiMajor == SWF_ABI_MAJOR && part.candidateCount == 3);
		CHECK(part.implVersion == 0 && part.hostName == nullptr);
		part.size = 0;
		CHECK(api->GetProviderInfo(&part) == SWF_E_INVALID);

		const SWF_EventFn fn = &Record;

		SWF_Subscription late = 0, early = 0, same = 0;
		CHECK(api->Subscribe(SWF_EVENT_WRITTEN, SWF_PHASE_POST, 10, fn, reinterpret_cast<void*>(2), &late) == SWF_OK);
		CHECK(api->Subscribe(SWF_EVENT_WRITTEN, SWF_PHASE_POST, -5, fn, reinterpret_cast<void*>(1), &early) == SWF_OK);
		CHECK(api->Subscribe(SWF_EVENT_WRITTEN, SWF_PHASE_POST, 10, fn, reinterpret_cast<void*>(3), &same) == SWF_OK);
		CHECK(api->Subscribe(0, SWF_PHASE_POST, 0, fn, nullptr, &same) == SWF_E_INVALID);
		CHECK(api->Subscribe(SWF_EVENT_WRITTEN, 0, 0, fn, nullptr, &same) == SWF_E_INVALID);
		CHECK(api->Subscribe(SWF_EVENT_WRITTEN, SWF_PHASE_POST, 0, fn, nullptr, nullptr) == SWF_E_INVALID);

		int object = 0;
		CHECK(api->NotifyWritten(&object, SWF_FIELD_HIDDEN | SWF_FIELD_FADE) == SWF_OK);
		CHECK((seen.order == std::vector<int>{ 1, 2, 3 }));
		CHECK(seen.object == &object && seen.fields == (SWF_FIELD_HIDDEN | SWF_FIELD_FADE));
		CHECK(seen.sequences[0] == seen.sequences[2]);  // one event, one sequence number

		const uint64_t firstSequence = seen.sequences[0];
		seen = {};
		CHECK(api->Unsubscribe(late) == SWF_OK);
		CHECK(api->Unsubscribe(late) == SWF_E_INVALID);
		CHECK(api->NotifyWritten(&object, SWF_FIELD_TRANSFORM) == SWF_OK);
		CHECK((seen.order == std::vector<int>{ 1, 3 }));
		CHECK(seen.sequences[0] > firstSequence);
		CHECK(api->NotifyWritten(nullptr, SWF_FIELD_TRANSFORM) == SWF_E_INVALID);

		// Bits the provider does not know reach the subscribers unchanged: a plugin may report a field newer than the provider.
		constexpr SWF_Fields newer = 1ull << 63;
		CHECK(api->NotifyWritten(&object, SWF_FIELD_MESH | newer) == SWF_OK);
		CHECK(seen.fields == (SWF_FIELD_MESH | newer));
		return 0;
	}
}

namespace
{
	// A stand-in engine object: a vtable whose DeleteThis (slot 1) counts deletions, the count at +0x8, the
	// flags at +0xF4, the alpha and shader properties at +0x120 and +0x128 (AE's layout).
	int deletions = 0;
	void Destructor(void*) {}
	void DeleteThis(void*) { ++deletions; }
	using Slot = void (*)(void*);
	constexpr Slot kVtable[] = { &Destructor, &DeleteThis };
	struct alignas(16) Fake
	{
		const Slot* vtable = kVtable;
		uint32_t refCount = 0;
		uint8_t bytes[0x130 - 12]{};
		uint32_t& Flags() { return *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(this) + 0xF4); }
		uint64_t& Shader() { return *reinterpret_cast<uint64_t*>(reinterpret_cast<uint8_t*>(this) + 0x128); }
	};

	struct WriteSeen
	{
		std::vector<uint32_t> phases;
		std::vector<uint64_t> fieldAtPre, fieldAtPost;
		Fake* object = nullptr;
		uint64_t before = 0, after = 0;
	} written;

	void RecordWrite(const SWF_EventHeader* event, uintptr_t*, void*)
	{
		const auto& write = *reinterpret_cast<const SWF_SceneWriteEvent*>(event);
		auto* object = static_cast<Fake*>(write.object);
		written.phases.push_back(event->phase);
		const uint64_t field = write.kind == SWF_WRITE_HIDDEN ? (object->Flags() & 1u) : object->Shader();
		(event->phase == SWF_PHASE_PRE ? written.fieldAtPre : written.fieldAtPost).push_back(field);
		written.object = object;
		written.before = write.before;
		written.after = write.after;
	}

	int SceneWrite()
	{
		Abc hosts;
		const SWF_Api* api = hosts.a.PostLoad();
		CHECK(api != nullptr && api->size >= sizeof(SWF_Api));
		SWF_Subscription subscription = 0;
		CHECK(api->Subscribe(SWF_EVENT_SCENE_WRITE, SWF_PHASE_PRE | SWF_PHASE_POST, 0, &RecordWrite, nullptr, &subscription) == SWF_OK);

		Fake geometry, first, second;
		geometry.Flags() = 0x40;
		CHECK(api->Write(SWF_WRITE_HIDDEN, &geometry, 1) == SWF_OK);
		CHECK(geometry.Flags() == 0x41);
		CHECK((written.phases == std::vector<uint32_t>{ SWF_PHASE_PRE, SWF_PHASE_POST }));
		CHECK((written.fieldAtPre == std::vector<uint64_t>{ 0 }) && (written.fieldAtPost == std::vector<uint64_t>{ 1 }));
		CHECK(written.object == &geometry && written.before == 0 && written.after == 1);

		written = {};
		CHECK(api->Write(SWF_WRITE_HIDDEN, &geometry, 1) == SWF_OK);  // no change: nothing fired
		CHECK(written.phases.empty());
		CHECK(api->Write(SWF_WRITE_HIDDEN, &geometry, 2) == SWF_E_INVALID);

		// A property swap: the new one referenced before PRE, the old one released after POST.
		const auto firstAddress = reinterpret_cast<uint64_t>(&first), secondAddress = reinterpret_cast<uint64_t>(&second);
		CHECK(api->Write(SWF_WRITE_SHADER_PROPERTY, &geometry, firstAddress) == SWF_OK);
		CHECK(geometry.Shader() == firstAddress && first.refCount == 1);
		written = {};
		CHECK(api->Write(SWF_WRITE_SHADER_PROPERTY, &geometry, secondAddress) == SWF_OK);
		CHECK((written.fieldAtPre == std::vector<uint64_t>{ firstAddress }) && (written.fieldAtPost == std::vector<uint64_t>{ secondAddress }));
		CHECK(written.before == firstAddress && written.after == secondAddress);
		CHECK(second.refCount == 1 && first.refCount == 0 && deletions == 1);
		CHECK(api->Write(SWF_WRITE_SHADER_PROPERTY, &geometry, 0) == SWF_OK);
		CHECK(geometry.Shader() == 0 && second.refCount == 0 && deletions == 2);

		// An alpha property's 16-bit flags at +0x30.
		auto& alphaFlags = *reinterpret_cast<uint16_t*>(reinterpret_cast<uint8_t*>(&first) + 0x30);
		alphaFlags = 0x00EC;
		written = {};
		CHECK(api->Write(SWF_WRITE_ALPHA_FLAGS, &first, 0x00ED) == SWF_OK);
		CHECK(alphaFlags == 0x00ED && written.before == 0x00EC && written.after == 0x00ED && written.phases.size() == 2);
		CHECK(api->Write(SWF_WRITE_ALPHA_FLAGS, &first, 0x10000) == SWF_E_INVALID);

		CHECK(api->Write(SWF_WRITE_SHADER_PROPERTY, nullptr, 0) == SWF_E_INVALID);
		CHECK(api->Write(99, &geometry, 0) == SWF_E_UNSUPPORTED);
		return 0;
	}
}

namespace
{
	// swf.hpp over host a's election: typed subscriptions, kept callables, writes and call arguments.
	int CppApi()
	{
		Abc hosts;
		CHECK(!swf::Api::Connect());  // no provider before the election
		const SWF_Api* raw = hosts.a.PostLoad();
		const swf::Api api = swf::Api::Connect();
		CHECK(api && api.Raw() == raw && api.AbiMinor() == SWF_ABI_MINOR);
		const auto info = api.ProviderInfo();
		CHECK(info && info->candidateCount == 3 && swf::VersionString(info->implVersion) == "0.2.0.0");

		// A callable with state, which the wrapper keeps, and one without, which takes its scratch.
		int object = 0;
		std::vector<SWF_Fields> fields;
		SWF_Subscription subscription = 0;
		CHECK(api.Subscribe<SWF_EVENT_WRITTEN>(SWF_PHASE_POST, 0, [&fields, &object](const SWF_WrittenEvent& event) {
			CHECK(event.object == &object);
			fields.push_back(event.fields);
		}, &subscription) == SWF_OK);
		static int statelessCalls = 0;
		CHECK(api.Subscribe<SWF_EVENT_WRITTEN>(SWF_PHASE_POST, 1, [](const SWF_WrittenEvent&, swf::Scratch scratch) {
			CHECK(scratch[0] == 0 && scratch[SWF_SCRATCH_WORDS - 1] == 0);
			++statelessCalls;
		}) == SWF_OK);
		CHECK(api.NotifyWritten(&object, SWF_FIELD_FADE) == SWF_OK);
		CHECK((fields == std::vector<SWF_Fields>{ SWF_FIELD_FADE }) && statelessCalls == 1);
		CHECK(api.Unsubscribe(subscription) == SWF_OK);
		CHECK(api.NotifyWritten(&object, SWF_FIELD_HIDDEN) == SWF_OK);
		CHECK(fields.size() == 1 && statelessCalls == 2);
		CHECK(api.Subscribe<SWF_EVENT_WRITTEN>(0, 0, [&fields](const SWF_WrittenEvent&) { fields.clear(); }) == SWF_E_INVALID);

		const SWF_Result filter = api.AddFilter<SWF_FILTER_SHOW>(0, [](const SWF_ShowFilterEvent&) { return false; });
		CHECK(filter == SWF_OK || filter == SWF_E_UNSUPPORTED);

		Fake geometry;
		CHECK(api.SetHidden(&geometry, true) == SWF_OK && (geometry.Flags() & 1));
		int changed = 0;
		CHECK(api.CheckIntegrity([&changed](const SWF_IntegrityEntry&) { ++changed; }) == static_cast<uint32_t>(changed));

		SWF_CallEvent call{};
		call.argCount = 3;
		call.args[0] = reinterpret_cast<uintptr_t>(&object);
		call.args[1] = std::bit_cast<uint32_t>(2.5f);
		call.args[2] = 1;
		call.result = static_cast<uint64_t>(-3);
		CHECK(swf::Arg<int*>(call, 0) == &object && swf::Arg<float>(call, 1) == 2.5f && swf::Arg<bool>(call, 2));
		CHECK(swf::Arg<uint32_t>(call, 3) == 0 && swf::Result<int32_t>(call) == -3);

		const swf::Api none;
		CHECK(!none && none.Caps() == 0 && none.NotifyWritten(&object, 0) == SWF_E_NOT_READY);
		CHECK(none.Subscribe<SWF_EVENT_WRITTEN>(SWF_PHASE_POST, 0, [](const SWF_WrittenEvent&) {}) == SWF_E_NOT_READY);
		return 0;
	}
}

int main(int argc, char** argv)
{
	CHECK(argc == 2);
	SetEnvironmentVariableA("SWF_RUNTIME_OVERRIDE", "1");
	SetEnvironmentVariableA("SWF_INI_PATH", TempPath("missing.ini").c_str());
	SetEnvironmentVariableA("SWF_LOG_PATH", TempPath(argv[1]).append(".log").c_str());

	struct Scenario
	{
		const char* name;
		int (*run)();
	};
	static constexpr Scenario kScenarios[] = {
		{ "order_abc", &OrderAbc },
		{ "order_cba", &OrderCba },
		{ "fallback", &Fallback },
		{ "all_fail", &AllFail },
		{ "pin_host", &PinHost },
		{ "pin_version", &PinVersion },
		{ "disabled", &Disabled },
		{ "unsupported_runtime", &UnsupportedRuntime },
		{ "late_candidate", &LateCandidate },
		{ "client_only", &ClientOnly },
		{ "old_provider_new_client", &OldProviderNewClient },
		{ "new_provider_old_client", &NewProviderOldClient },
		{ "dropped_major", &DroppedMajor },
		{ "tie_by_abi", &TieByAbi },
		{ "v1_first", &V1First },
		{ "v1_last", &V1Last },
		{ "v1_early", &V1Early },
		{ "v1_pinned_first", &V1PinnedFirst },
		{ "v1_pinned_last", &V1PinnedLast },
		{ "v1_fallback", &V1Fallback },
		{ "dispatch", &Dispatch },
		{ "scene_write", &SceneWrite },
		{ "cpp_api", &CppApi },
	};
	for (const Scenario& scenario : kScenarios)
		if (std::strcmp(scenario.name, argv[1]) == 0)
			return scenario.run();
	std::fprintf(stderr, "unknown scenario %s\n", argv[1]);
	return 2;
}
