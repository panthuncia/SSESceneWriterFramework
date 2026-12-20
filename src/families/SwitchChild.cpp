// NiSwitchNode::OnVisible's write (SWF_HOOK_SWITCH_CHILD_UPDATE), shared by the family's detour and SWF_Api::Write. The layout is
// the same on every supported runtime.
#include "families/SwitchChild.h"

#include "core/Dispatch.h"

#include <atomic>
#include <cstddef>

namespace swf::inline SWF_NAMESPACE::switches
{
	namespace
	{
		constexpr std::size_t kChildrenData = 0x118;      // NiNode::children's data
		constexpr std::size_t kChildrenCapacity = 0x120;  // and its uint16 capacity
		constexpr std::size_t kSwitchFlags = 0x128;       // uint16; bit 1 is passed to the child's update
		constexpr std::size_t kIndex = 0x12C;             // int32, -1 for none
		constexpr std::size_t kUpdateTime = 0x130;        // float
		constexpr std::size_t kRevision = 0x134;          // uint32
		constexpr std::size_t kChildRevisions = 0x138;    // NiTPrimitiveArray<uint32>: data at +0x8, uint16 capacity at +0x10
		constexpr std::size_t kUpdateDownwardPassSlot = 0x2C;

		std::atomic<std::uintptr_t> setRevision{ 0 };

		template <class T>
		T Read(const void* object, std::size_t offset)
		{
			return *reinterpret_cast<const T*>(static_cast<const std::byte*>(object) + offset);
		}

		// NiUpdateData as OnVisible builds it on its stack.
		struct UpdateData
		{
			float time;
			std::uint32_t flags;
		};
	}

	bool Stale(const void* node, StaleChild& out)
	{
		const auto index = Read<std::int32_t>(node, kIndex);
		if (index < 0)
			return false;
		// The engine reads both arrays at the index unchecked; a slot past either capacity is left to it.
		const auto slot = static_cast<std::uint32_t>(index);
		const auto* revisions = Read<const std::uint32_t*>(node, kChildRevisions + 0x8);
		if (slot >= Read<std::uint16_t>(node, kChildrenCapacity) || !revisions || slot >= Read<std::uint16_t>(node, kChildRevisions + 0x10))
			return false;
		void* child = Read<void* const*>(node, kChildrenData)[slot];
		const auto revision = Read<std::uint32_t>(node, kRevision);
		if (!child || revisions[slot] == revision)
			return false;
		out = { child, slot, revisions[slot], revision };
		return true;
	}

	void Bind(std::uintptr_t a_setRevision) { setRevision.store(a_setRevision, std::memory_order_release); }

	bool Bound() { return setRevision.load(std::memory_order_acquire) != 0; }

	bool Followed() { return dispatch::Events().CountWord(SWF_EVENT_CALL(SWF_HOOK_SWITCH_CHILD_UPDATE))->load(std::memory_order_relaxed) != 0; }

	void Update(void* node, const StaleChild& stale)
	{
		dispatch::Call call(SWF_EVENT_CALL(SWF_HOOK_SWITCH_CHILD_UPDATE));
		SWF_CallEvent event{};
		event.header.size = sizeof(event);
		event.header.id = SWF_EVENT_CALL(SWF_HOOK_SWITCH_CHILD_UPDATE);
		event.hook = SWF_HOOK_SWITCH_CHILD_UPDATE;
		event.argCount = 3;
		event.args[0] = reinterpret_cast<std::uintptr_t>(node);
		event.args[1] = reinterpret_cast<std::uintptr_t>(stale.child);
		event.args[2] = stale.index;
		if (!call.Empty())
			call.Pre(event.header);
		auto* base = static_cast<std::byte*>(node);
		using SetRevision = void (*)(void*, std::uint32_t, const std::uint32_t*);
		reinterpret_cast<SetRevision>(setRevision.load(std::memory_order_acquire))(base + kChildRevisions, stale.index,
			reinterpret_cast<const std::uint32_t*>(base + kRevision));
		UpdateData data{ Read<float>(node, kUpdateTime), (Read<std::uint16_t>(node, kSwitchFlags) >> 1) & 1u };
		using UpdateDownwardPass = void (*)(void*, UpdateData*, std::uint32_t);
		(*static_cast<UpdateDownwardPass* const*>(stale.child))[kUpdateDownwardPassSlot](stale.child, &data, 0);
		if (!call.Empty())
			call.Post(event.header);
	}
}
