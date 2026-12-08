#pragma once

// The writers of a portal graph's always-render list (SWF_CAP_ALWAYS_RENDER). Each is a call hook (SWF_EVENT_CALL, PRE and POST)
// that also reports the list's changes as SWF_EVENT_ALWAYS_RENDER, by comparing the list before and after the writer.

#include "families/CallHook.h"

#include <cstdint>
#include <vector>

namespace swf::inline SWF_NAMESPACE::always_render
{
	/// The list as it was before a writer: its objects, each held by SWF until Report lets it go. Not taken when nothing listens
	/// or the writer is nested in another one on this thread.
	struct Before
	{
		void* graph = nullptr;
		std::vector<void*> objects;
		bool taken = false;
		bool counted = false;  // Take marked this thread as inside a writer
	};

	/// The list before the writer runs, on the writer's thread. Marks this thread as inside a writer.
	Before Take(void* graph);
	/// After the writer: one event per object that entered or left, then the holds let go. Clears the mark Take set.
	void Report(Before& before, std::uint32_t hook);
	/// Before the graph's destructor: `removed` for each object still listed.
	void ReportDestroy(void* graph);

	/// A list writer's hook: the call events, and the list's changes around the call.
	template <std::uint32_t Hook, class Signature>
	struct ListHook;

	template <std::uint32_t Hook, class... Args>
	struct ListHook<Hook, void(void*, Args...)>
	{
		static inline void (*original)(void*, Args...) = nullptr;

		static void Thunk(void* graph, Args... args)
		{
			Before before;
			if constexpr (Hook == SWF_HOOK_PORTAL_GRAPH_DESTROY)
				ReportDestroy(graph);
			else
				before = Take(graph);
			dispatch::Call call(SWF_EVENT_CALL(Hook));
			if (call.Empty()) {
				original(graph, args...);
			} else {
				SWF_CallEvent event{};
				event.header.size = sizeof(event);
				event.header.id = SWF_EVENT_CALL(Hook);
				event.hook = Hook;
				event.argCount = 1 + sizeof...(Args);
				event.args[0] = calls::Word(graph);
				std::uint32_t i = 1;
				((event.args[i++] = calls::Word(args)), ...);
				call.Pre(event.header);
				original(graph, args...);
				call.Post(event.header);
			}
			Report(before, Hook);
		}

		static void** OriginalSlot() { return reinterpret_cast<void**>(&original); }
		static void* ThunkAddress() { return reinterpret_cast<void*>(&Thunk); }
	};
}
