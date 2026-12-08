// SWF_EVENT_ALWAYS_RENDER: a portal graph's always-render list, compared before and after each of its writers.
#include "families/AlwaysRender.h"

#include "core/Dispatch.h"
#include "tables/Tables.h"

#include <algorithm>
#include <cstddef>
#include <intrin.h>

namespace swf::inline SWF_NAMESPACE::always_render
{
	namespace
	{
		// BSPortalGraph (SE/AE): alwaysRenderChildren, a BSTArray<NiPointer<NiAVObject>> (its data, and its count at +0x68).
		constexpr std::size_t kList = 0x58;
		constexpr std::size_t kListCount = 0x68;

		// Writers nested on this thread: only the outermost one reports.
		thread_local std::uint32_t t_depth = 0;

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

		/// The graph's listed objects, in list order, nulls left out.
		void ReadList(void* a_graph, std::vector<void*>& a_out)
		{
			const auto* bytes = static_cast<const std::byte*>(a_graph);
			void* const* data = *reinterpret_cast<void* const* const*>(bytes + kList);
			const std::uint32_t count = *reinterpret_cast<const std::uint32_t*>(bytes + kListCount);
			if (!data)
				return;
			for (std::uint32_t i = 0; i < count; ++i)
				if (data[i])
					a_out.push_back(data[i]);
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

	Before Take(void* graph)
	{
		Before before;
		before.counted = true;
		if (t_depth++ != 0 || !graph || !Listening())
			return before;
		before.graph = graph;
		before.taken = true;
		ReadList(graph, before.objects);
		for (void* object : before.objects)
			AddRef(object);
		return before;
	}

	void Report(Before& before, std::uint32_t hook)
	{
		if (before.counted)
			--t_depth;
		if (!before.taken)
			return;
		std::vector<void*> after;
		ReadList(before.graph, after);
		std::vector<void*> was = before.objects;
		std::ranges::sort(was);
		std::ranges::sort(after);
		// Those that left first: SWF's hold keeps them alive through their callbacks. Those that entered are held by the list.
		for (void* object : was)
			if (!std::ranges::binary_search(after, object))
				Fire(before.graph, object, SWF_ALWAYS_RENDER_REMOVED, hook);
		for (void* object : after)
			if (!std::ranges::binary_search(was, object))
				Fire(before.graph, object, SWF_ALWAYS_RENDER_ADDED, hook);
		for (void* object : before.objects)
			Release(object);
		before.objects.clear();
		before.taken = false;
	}

	void ReportDestroy(void* graph)
	{
		if (!graph || !Listening())
			return;
		// The list still holds each object: the destructor releases them after.
		std::vector<void*> listed;
		ReadList(graph, listed);
		for (void* object : listed)
			Fire(graph, object, SWF_ALWAYS_RENDER_REMOVED, SWF_HOOK_PORTAL_GRAPH_DESTROY);
	}
}
