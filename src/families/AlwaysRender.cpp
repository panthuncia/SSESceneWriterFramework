// SWF_EVENT_ALWAYS_RENDER: a portal graph's always-render list, what each of its writers can change compared before and after it.
#include "families/AlwaysRender.h"

#include "core/Dispatch.h"
#include "tables/Tables.h"

#include <algorithm>
#include <cstddef>
#include <intrin.h>
#include <iterator>
#include <span>
#include <utility>

namespace swf::inline SWF_NAMESPACE::always_render
{
	namespace
	{
		// BSPortalGraph (SE/AE): alwaysRenderChildren, a BSTArray<NiPointer<NiAVObject>> (its data, and its count at +0x68).
		constexpr std::size_t kList = 0x58;
		constexpr std::size_t kListCount = 0x68;

		// The state before this thread's outermost writer, while one runs.
		thread_local Before* t_before = nullptr;

		const SceneLayout& Layout()
		{
			return tables::Active().targets->scene;
		}

		void AddRef(void* a_object)
		{
			_InterlockedIncrement(reinterpret_cast<volatile long*>(static_cast<std::byte*>(a_object) + Layout().refCount));
		}

		// NiRefObject::DecRefCount: DeleteThis (a vtable slot) when the count reaches 0.
		void Release(void* a_object)
		{
			if (_InterlockedDecrement(reinterpret_cast<volatile long*>(static_cast<std::byte*>(a_object) + Layout().refCount)) == 0) {
				using DeleteThis = void (*)(void*);
				const auto* vtable = *static_cast<DeleteThis* const*>(a_object);
				vtable[Layout().deleteThisSlot](a_object);
			}
		}

		bool Listening()
		{
			return *dispatch::Events().CountWord(SWF_EVENT_ALWAYS_RENDER) != 0;
		}

		std::span<void* const> List(void* a_graph)
		{
			const auto* bytes = static_cast<const std::byte*>(a_graph);
			void* const* data = *reinterpret_cast<void* const* const*>(bytes + kList);
			return { data, data ? *reinterpret_cast<const std::uint32_t*>(bytes + kListCount) : 0 };
		}

		bool Listed(void* a_graph, void* a_object)
		{
			const auto list = List(a_graph);
			return std::ranges::find(list, a_object) != list.end();
		}

		/// The graph's listed objects, in list order, nulls left out.
		std::vector<void*> ReadList(void* a_graph)
		{
			const auto list = List(a_graph);
			std::vector<void*> objects;
			objects.reserve(list.size());
			std::ranges::copy_if(list, std::back_inserter(objects), [](void* object) { return object != nullptr; });
			return objects;
		}

		// An object is kept as it was before the first writer that could change it.
		bool Watched(const Before& a_before, void* a_graph, void* a_object)
		{
			return std::ranges::any_of(a_before.objects, [&](const auto& entry) { return entry.graph == a_graph && entry.object == a_object; });
		}
		bool Watched(const Before& a_before, void* a_graph)
		{
			return std::ranges::any_of(a_before.lists, [&](const auto& entry) { return entry.graph == a_graph; });
		}

		void Fire(void* a_graph, void* a_object, std::uint32_t a_change, std::uint32_t a_hook)
		{
			SWF_AlwaysRenderEvent event{};
			event.header.size = sizeof(event);
			event.header.id = SWF_EVENT_ALWAYS_RENDER;
			event.graph = a_graph;
			event.object = a_object;
			event.change = a_change;
			event.hook = a_hook;
			dispatch::Fire(event.header);
		}
	}

	namespace
	{
		void Report(const Before& a_before, std::uint32_t a_hook)
		{
			std::vector<std::pair<void*, void*>> left, entered;  // graph, object
			for (const auto& [graph, object, listed] : a_before.objects)
				if (const bool now = Listed(graph, object); now != listed)
					(now ? entered : left).emplace_back(graph, object);
			for (const auto& [graph, objects] : a_before.lists) {
				auto after = ReadList(graph);
				// Most commits have nothing queued. Their queues do not tell: another thread can fill them before the commit has the graph lock.
				if (after == objects)
					continue;
				auto was = objects;
				std::ranges::sort(was);
				std::ranges::sort(after);
				for (void* object : was)
					if (!std::ranges::binary_search(after, object) && !Watched(a_before, graph, object))
						left.emplace_back(graph, object);
				for (void* object : after)
					if (!std::ranges::binary_search(was, object) && !Watched(a_before, graph, object))
						entered.emplace_back(graph, object);
			}
			// Those that left first: SWF's hold keeps them alive through their callbacks. Those that entered are held by the list.
			for (const auto& [graph, object] : left)
				Fire(graph, object, SWF_ALWAYS_RENDER_REMOVED, a_hook);
			for (const auto& [graph, object] : entered)
				Fire(graph, object, SWF_ALWAYS_RENDER_ADDED, a_hook);
			for (const auto& entry : a_before.objects)
				if (entry.listed)
					Release(entry.object);
			for (const auto& list : a_before.lists)
				for (void* object : list.objects)
					Release(object);
		}
	}

	Scope::Scope(std::uint32_t hook, void* graph) :
		Scope(hook)
	{
		if (!t_before->listening || !graph || Watched(*t_before, graph))
			return;
		auto& objects = t_before->lists.emplace_back(graph, ReadList(graph)).objects;
		for (void* object : objects)
			AddRef(object);
	}

	Scope::Scope(std::uint32_t hook, void* graph, void* object) :
		Scope(hook)
	{
		if (!t_before->listening || !graph || !object || Watched(*t_before, graph) || Watched(*t_before, graph, object))
			return;
		const bool listed = Listed(graph, object);
		if (listed)
			AddRef(object);
		t_before->objects.emplace_back(graph, object, listed);
	}

	Scope::Scope(std::uint32_t a_hook) :
		hook(a_hook), outermost(!t_before)
	{
		if (!outermost)
			return;
		before.listening = Listening();
		t_before = &before;
	}

	Scope::~Scope()
	{
		if (!outermost)
			return;
		// A callback's own writers report for themselves.
		t_before = nullptr;
		if (before.listening)
			Report(before, hook);
	}

	void ReportDestroy(void* graph)
	{
		if (!graph || !Listening())
			return;
		// The list still holds each object: the destructor releases them after.
		for (void* object : ReadList(graph))
			Fire(graph, object, SWF_ALWAYS_RENDER_REMOVED, SWF_HOOK_PORTAL_GRAPH_DESTROY);
	}
}
