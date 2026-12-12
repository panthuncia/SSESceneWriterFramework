// The always-render list's events, run through the writers' hooks on a fake portal graph: one event per object whose membership
// changed, with writers nested as SE's commit and a subscriber's callback nest them.
#include "core/Dispatch.h"
#include "families/AlwaysRender.h"
#include "tables/Tables.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <tuple>
#include <utility>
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
	using namespace swf;
	using Commit = always_render::ListHook<SWF_HOOK_PORTAL_GRAPH_COMMIT, void(void*)>;
	using Add = always_render::ListHook<SWF_HOOK_PORTAL_GRAPH_ADD, void(void*, void*)>;
	using Remove = always_render::ListHook<SWF_HOOK_PORTAL_GRAPH_REMOVE, void(void*, void*)>;
	using Destroy = always_render::ListHook<SWF_HOOK_PORTAL_GRAPH_DESTROY, void(void*)>;

	struct Object
	{
		const void* const* vtable;
		std::int32_t references = 0;
		bool dead = false;

		Object();
	};
	void DeleteThis(Object* object) { object->dead = true; }
	const void* const kVtable[] = { nullptr, reinterpret_cast<const void*>(&DeleteThis) };
	Object::Object() :
		vtable(kVtable) {}
	static_assert(offsetof(Object, references) == 8);

	void Hold(Object* object) { ++object->references; }
	void Drop(Object* object)
	{
		if (--object->references == 0)
			DeleteThis(object);
	}

	// BSPortalGraph's list (+0x58, count +0x68), with its queues beside it.
	struct Graph
	{
		std::byte before[0x58]{};
		Object** data = nullptr;
		std::uint64_t capacity = 0;
		std::uint32_t count = 0;
		std::vector<Object*> list, adds, removals;

		void Store()
		{
			data = list.data();
			count = static_cast<std::uint32_t>(list.size());
		}
	};
	static_assert(offsetof(Graph, data) == 0x58 && offsetof(Graph, count) == 0x68);

	std::function<void()> insideRemove;  // runs at the end of the next remove, inside it

	void EngineAdd(void* self, void* child)
	{
		auto& graph = *static_cast<Graph*>(self);
		auto* object = static_cast<Object*>(child);
		if (std::ranges::find(graph.list, object) == graph.list.end()) {
			Hold(object);
			graph.list.push_back(object);
			graph.Store();
		}
	}
	void EngineRemove(void* self, void* child)
	{
		auto& graph = *static_cast<Graph*>(self);
		auto* object = static_cast<Object*>(child);
		if (const auto it = std::ranges::find(graph.list, object); it != graph.list.end()) {
			graph.list.erase(it);
			graph.Store();
			Drop(object);
		}
		if (auto inside = std::exchange(insideRemove, nullptr))
			inside();
	}
	// SE's commit: the add itself for each queued object.
	void EngineCommit(void* self)
	{
		auto& graph = *static_cast<Graph*>(self);
		for (Object* object : std::exchange(graph.adds, {}))
			Add::Thunk(&graph, object);
		for (Object* object : std::exchange(graph.removals, {})) {
			if (const auto it = std::ranges::find(graph.list, object); it != graph.list.end()) {
				graph.list.erase(it);
				graph.Store();
				Drop(object);
			}
		}
	}
	void EngineDestroy(void* self)
	{
		auto& graph = *static_cast<Graph*>(self);
		for (Object* object : std::exchange(graph.list, {}))
			Drop(object);
		graph.Store();
	}

	using Change = std::tuple<void*, void*, std::uint32_t, std::uint32_t>;  // graph, object, change, hook
	std::vector<Change> changes;
	std::function<void()> insideCallback;

	void OnChange(const SWF_EventHeader* header, std::uintptr_t*, void*)
	{
		const auto& event = *reinterpret_cast<const SWF_AlwaysRenderEvent*>(header);
		const auto* object = static_cast<const Object*>(event.object);
		CHECK(!object->dead && object->references > 0);
		changes.emplace_back(event.graph, event.object, event.change, event.hook);
		if (auto inside = std::exchange(insideCallback, nullptr))
			inside();
	}

	std::vector<Change> Taken() { return std::exchange(changes, {}); }

	constexpr auto kAdded = SWF_ALWAYS_RENDER_ADDED, kRemoved = SWF_ALWAYS_RENDER_REMOVED;
	constexpr auto kCommit = SWF_HOOK_PORTAL_GRAPH_COMMIT, kAdd = SWF_HOOK_PORTAL_GRAPH_ADD, kRemove = SWF_HOOK_PORTAL_GRAPH_REMOVE;
}

int main()
{
	CHECK(tables::Select(SWF_RUNTIME_AE_1_6_1170));
	Commit::original = &EngineCommit;
	Add::original = &EngineAdd;
	Remove::original = &EngineRemove;
	Destroy::original = &EngineDestroy;

	Graph graph, other;
	Object a, b, c, d;

	// Nothing listens: the writers run and no object is held.
	Add::Thunk(&graph, &a);
	CHECK(graph.count == 1 && a.references == 1);

	dispatch::Entry entry;
	entry.event = &OnChange;
	entry.phases = SWF_PHASE_POST;
	SWF_Subscription subscription = 0;
	CHECK(dispatch::Events().Add(SWF_EVENT_ALWAYS_RENDER, entry, &subscription) == SWF_OK);

	// The add and the remove: an event only for a change, and an object whose last reference was the list's lives through its event.
	Add::Thunk(&graph, &a);
	CHECK(Taken().empty() && a.references == 1);
	Add::Thunk(&graph, &b);
	CHECK((Taken() == std::vector<Change>{ { &graph, &b, kAdded, kAdd } }) && b.references == 1);
	Remove::Thunk(&graph, &c);
	CHECK(Taken().empty());
	Remove::Thunk(&graph, &b);
	CHECK((Taken() == std::vector<Change>{ { &graph, &b, kRemoved, kRemove } }) && b.references == 0 && b.dead);
	b.dead = false;

	// The commit: the adds nested in it are its own, those that left come first, and an object it adds and removes fires nothing.
	graph.adds = { &a, &b, &c, &d };
	graph.removals = { &a, &d };
	Commit::Thunk(&graph);
	auto taken = Taken();
	CHECK(taken.size() == 3 && taken[0] == Change(&graph, &a, kRemoved, kCommit) && a.dead);
	CHECK(std::ranges::find(taken, Change(&graph, &b, kAdded, kCommit)) != taken.end());
	CHECK(std::ranges::find(taken, Change(&graph, &c, kAdded, kCommit)) != taken.end());
	CHECK(b.references == 1 && c.references == 1 && d.references == 0);
	a.dead = d.dead = false;
	Commit::Thunk(&graph);
	CHECK(Taken().empty() && b.references == 1 && c.references == 1);

	// Writers nested in a remove: the outer one reports them all, removals first. The object put back fires nothing.
	insideRemove = [&] {
		Add::Thunk(&graph, &a);
		Add::Thunk(&other, &d);
		Add::Thunk(&graph, &b);
		Remove::Thunk(&graph, &c);
		CHECK(changes.empty());
	};
	Hold(&b);
	Remove::Thunk(&graph, &b);
	CHECK((Taken() == std::vector<Change>{ { &graph, &c, kRemoved, kRemove }, { &graph, &a, kAdded, kRemove }, { &other, &d, kAdded, kRemove } }));
	Drop(&b);
	CHECK(a.references == 1 && b.references == 1 && c.dead && d.references == 1);
	c.dead = false;

	// A commit nested in a remove: the remove's object is compared with how it was before the remove, the rest with before the commit.
	graph.adds = { &b, &c };
	graph.removals = { &a };
	insideRemove = [&] { Commit::Thunk(&graph); };
	Hold(&b);
	Remove::Thunk(&graph, &b);
	CHECK((Taken() == std::vector<Change>{ { &graph, &a, kRemoved, kRemove }, { &graph, &c, kAdded, kRemove } }));
	Drop(&b);
	CHECK(a.dead && b.references == 1 && c.references == 1);
	a.dead = false;

	// A writer called by an event's callback is an outermost one.
	insideCallback = [&] { Add::Thunk(&graph, &a); };
	Remove::Thunk(&graph, &c);
	CHECK((Taken() == std::vector<Change>{ { &graph, &c, kRemoved, kRemove }, { &graph, &a, kAdded, kAdd } }));

	Destroy::Thunk(&graph);
	taken = Taken();
	CHECK(taken.size() == 2 && std::get<2>(taken[0]) == kRemoved && std::get<3>(taken[0]) == SWF_HOOK_PORTAL_GRAPH_DESTROY);
	CHECK(a.dead && b.dead && d.references == 1);

	std::puts("always-render list: all checks passed");
	return 0;
}
