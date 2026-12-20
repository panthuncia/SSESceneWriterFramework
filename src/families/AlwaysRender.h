#pragma once

// The writers of a portal graph's always-render list (SWF_CAP_ALWAYS_RENDER). Each is a call hook (SWF_EVENT_CALL, PRE and POST)
// that also reports the list's changes as SWF_EVENT_ALWAYS_RENDER, by comparing what it can change before and after it.

#include "families/CallHook.h"

#include <cstdint>
#include <vector>

namespace swf::inline SWF_NAMESPACE::always_render
{
	/// What a thread's outermost writer, and those nested in it, can change, as it was before each of them. Every object listed then is
	/// held by SWF until Report lets it go.
	struct Before
	{
		/// The add and the remove change the membership of the object they are given and of no other.
		struct Object
		{
			void* graph = nullptr;
			void* object = nullptr;
			bool listed = false;
		};
		struct List
		{
			void* graph = nullptr;
			std::vector<void*> objects;
		};
		std::vector<Object> objects;
		std::vector<List> lists;
		bool listening = false;
	};

	/// Around a list writer, on its thread: the outermost one fires the events, for the writers nested in it too.
	class Scope
	{
	public:
		/// The commit, which can change the whole list.
		Scope(std::uint32_t hook, void* graph);
		/// The add and the remove.
		Scope(std::uint32_t hook, void* graph, void* object);
		~Scope();
		Scope(const Scope&) = delete;
		Scope& operator=(const Scope&) = delete;

	private:
		explicit Scope(std::uint32_t hook);

		std::uint32_t hook;
		bool outermost;
		Before before;
	};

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
			if constexpr (Hook == SWF_HOOK_PORTAL_GRAPH_DESTROY) {
				ReportDestroy(graph);
				Run(graph, args...);
			} else {
				const Scope scope(Hook, graph, args...);
				Run(graph, args...);
			}
		}

		static void Run(void* graph, Args... args)
		{
			dispatch::Call call(SWF_EVENT_CALL(Hook));
			if (call.Empty()) {
				original(graph, args...);
				return;
			}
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

		static void** OriginalSlot() { return reinterpret_cast<void**>(&original); }
		static void* ThunkAddress() { return reinterpret_cast<void*>(&Thunk); }
	};
}
