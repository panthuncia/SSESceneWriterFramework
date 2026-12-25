// Runs the detour families end to end against code in this executable: fake vtables in static
// data carrying real MSVC RTTI layouts (so VtableMatches reads them as it reads the game's), real
// functions detoured by Detours, fake nodes with NiNode's child array at its AE offsets, and a
// synthetic code region for the moves' call sites.
#include "../common/FakeRtti.h"
#include "core/Dispatch.h"
#include "core/Writes.h"
#include "families/CallHook.h"
#include "families/DetourFamilies.h"
#include "hooking/Hooks.h"

#include <Windows.h>

#include <algorithm>
#include <bit>
#include <string>
#include <utility>
#include <vector>

namespace
{
	using namespace swf;
	using namespace fake;
	using FakeVtable = fake::Vtable;

	std::vector<std::string> trace;  // what the "engine" functions did

	// ---- Fake nodes: vtable at +0, children data at +0x118, freeIdx at +0x122, userData at +0xF8.
	struct FakeNode
	{
		alignas(16) std::byte bytes[0x200]{};
		void* children[8]{};

		explicit FakeNode(FakeVtable* vtable = nullptr)
		{
			*reinterpret_cast<void**>(bytes) = vtable ? vtable->slots : nullptr;
			*reinterpret_cast<void***>(bytes + 0x118) = children;
		}
		std::uint16_t& FreeIdx() { return *reinterpret_cast<std::uint16_t*>(bytes + 0x122); }
		void*& UserData() { return *reinterpret_cast<void**>(bytes + 0xF8); }
		void* Self() { return bytes; }
	};

	// ---- A child with NiRefObject's count and DeleteThis.
	struct FakeChild
	{
		void* const* vtable = nullptr;
		volatile long count = 1;
		bool deleted = false;
		static void DeleteThis(void* self) { static_cast<FakeChild*>(self)->deleted = true; }
		static inline void* const slots[] = { nullptr, reinterpret_cast<void*>(&DeleteThis) };
		FakeChild() :
			vtable(slots) {}
	};

	FakeNode* NodeOf(void* self) { return reinterpret_cast<FakeNode*>(self); }

	// ---- The "engine" child edits (distinct bodies so the linker does not fold them).
	__declspec(noinline) void NodeAttach(void* self, void* child, bool)
	{
		trace.push_back("attach");
		auto* node = NodeOf(self);
		node->children[node->FreeIdx()++] = child;
	}
	__declspec(noinline) void NodeDetach1(void* self, void* child, void*)
	{
		trace.push_back("detach1");
		auto* node = NodeOf(self);
		for (auto& slot : node->children)
			if (slot == child)
				slot = nullptr;
	}
	__declspec(noinline) void NodeDetach2(void* self, void* child) { trace.push_back("detach2"), NodeDetach1(self, child, nullptr); }
	__declspec(noinline) void NodeDetachAt1(void* self, std::uint32_t index, void*) { trace.push_back("detachAt1"), NodeOf(self)->children[index] = nullptr; }
	bool stranger = false;    // the next detach names an object that is no child
	bool keepsChild = false;  // the next detach at a slot takes nothing out
	__declspec(noinline) void NodeDetachAt2(void* self, std::uint32_t index)
	{
		trace.push_back("detachAt2");
		if (!keepsChild)
			NodeOf(self)->children[index] = nullptr;
	}
	__declspec(noinline) void NodeSetAt1(void* self, std::uint32_t index, void* child, void*) { trace.push_back("setAt1"), NodeOf(self)->children[index] = child; }
	__declspec(noinline) void NodeSetAt2(void* self, std::uint32_t index, void* child) { trace.push_back("setAt2"), NodeOf(self)->children[index] = child; }
	__declspec(noinline) void NodeRemoveAll(void* self)
	{
		trace.push_back("removeAll");
		auto* node = NodeOf(self);
		for (auto& slot : node->children)
			slot = nullptr;
		node->FreeIdx() = 0;
	}
	/** @brief Takes the child list (+0x110 of its node), as the engine's does. */
	__declspec(noinline) void CompactList(void* list)
	{
		trace.push_back("compact");
		auto* node = NodeOf(static_cast<std::byte*>(list) - 0x110);
		std::uint16_t count = 0;
		for (std::uint16_t i = 0; i < node->FreeIdx(); ++i)
			if (void* child = std::exchange(node->children[i], nullptr))
				node->children[count++] = child;
		node->FreeIdx() = count;
	}
	__declspec(noinline) void DecalDetach2(void* self, void* child) { trace.push_back("decal-detach2"), NodeDetach1(self, child, nullptr); }
	__declspec(noinline) void SwitchAttach(void* self, void* child, bool first) { trace.push_back("switch-attach"), NodeAttach(self, child, first); }
	__declspec(noinline) void SwitchOther(void* self, void*) { trace.push_back("switch-other"), (void)self; }

	// Another plugin's swap of NiNode's attach, before SWF: it calls on to the engine's, as write_vfunc's thunks do.
	void ForeignAttach(void* self, void* child, bool first) { trace.push_back("foreign attach"), NodeAttach(self, child, first); }

	void FillNodeSlots(FakeVtable& vtable)
	{
		vtable.slots[0x35] = reinterpret_cast<void*>(&NodeAttach);
		vtable.slots[0x37] = reinterpret_cast<void*>(&NodeDetach1);
		vtable.slots[0x38] = reinterpret_cast<void*>(&NodeDetach2);
		vtable.slots[0x39] = reinterpret_cast<void*>(&NodeDetachAt1);
		vtable.slots[0x3A] = reinterpret_cast<void*>(&NodeDetachAt2);
		vtable.slots[0x3B] = reinterpret_cast<void*>(&NodeSetAt1);
		vtable.slots[0x3C] = reinterpret_cast<void*>(&NodeSetAt2);
	}

	// ---- Event capture.
	std::vector<SWF_ChildEvent> childEvents;
	std::vector<void*> switchEvents;
	std::vector<SWF_MovedEvent> movedEvents;
	std::vector<SWF_CallEvent> callEvents;

	void Subscribe(std::uint32_t id, std::uint32_t phases, SWF_EventFn fn)
	{
		dispatch::Entry entry;
		entry.event = fn;
		entry.phases = phases;
		SWF_Subscription subscription = 0;
		CHECK(dispatch::Events().Add(id, entry, &subscription) == SWF_OK);
	}

	// ---- Fade and material "engine" functions.
	__declspec(noinline) void FadeOnVisibleImpl(void*, void*, std::int32_t group) { trace.push_back("onVisible " + std::to_string(group)); }
	__declspec(noinline) std::uint64_t FadeUpdateImpl(void*, float amount, void*)
	{
		trace.push_back("fadeUpdate");
		return static_cast<std::uint64_t>(amount * 100.0f);
	}
	__declspec(noinline) void FadeLodLevelImpl(void*, float) { trace.push_back("lodLevel"); }
	__declspec(noinline) void FadeSetRangeImpl(void*, float, float) { trace.push_back("setRange"); }
	__declspec(noinline) void FadeSetLodTypeImpl(void*, std::uint8_t type) { trace.push_back("lodType " + std::to_string(type)); }
	__declspec(noinline) std::uint64_t FadeSnapImpl(void*, void*) { trace.push_back("snap"); return 0; }

	template <int V>
	__declspec(noinline) void MaterialCopy(void*, void*) { trace.push_back("copy " + std::to_string(V)); }
	template <int V>
	__declspec(noinline) void MaterialLoad(void*, std::uint64_t, void*) { trace.push_back("load " + std::to_string(V)); }
	template <int V>
	__declspec(noinline) void MaterialClear(void*) { trace.push_back("clear " + std::to_string(V)); }
	template <int V>
	__declspec(noinline) void MaterialReceive(void*, bool, bool, bool, bool, bool e) { trace.push_back("receive " + std::to_string(V) + (e ? "e" : "")); }
	__declspec(noinline) void FloatUpdate(void*, void*) { trace.push_back("float"); }
	__declspec(noinline) void ColorUpdate(void*, void*) { trace.push_back("color"); }
	__declspec(noinline) void WaterNormalsUpdateImpl(void*) { trace.push_back("water normals"); }
	__declspec(noinline) void TestRefUpdate(void*, void*) { trace.push_back("test ref"); }

	template <int... V>
	void FillMaterials(HookTargets& targets, std::integer_sequence<int, V...>)
	{
		((targets.lightingMaterials[V] = [] {
			static char name[64];
			std::snprintf(name, sizeof(name), ".?AVMaterial%d@@", V);
			FakeVtable& vtable = NewVtable(name);
			vtable.slots[0x02] = reinterpret_cast<void*>(&MaterialCopy<V>);
			vtable.slots[0x08] = reinterpret_cast<void*>(&MaterialLoad<V>);
			vtable.slots[0x09] = reinterpret_cast<void*>(&MaterialClear<V>);
			vtable.slots[0x0A] = reinterpret_cast<void*>(&MaterialReceive<V>);
			return Ref(vtable);
		}()),
			...);
	}

	// ---- The tree animation list: add, a vetoable remove, clear.
	__declspec(noinline) void AnimAdd(void*, void* node, std::uint64_t, std::uint64_t) { trace.push_back("anim add " + std::to_string(node != nullptr)); }
	__declspec(noinline) std::uint64_t AnimRemove(void*, void*)
	{
		trace.push_back("anim remove");
		return 7;
	}
	__declspec(noinline) std::uint64_t AnimClear(void*, std::uint64_t, std::uint64_t, std::uint64_t)
	{
		trace.push_back("anim clear");
		return 9;
	}

	// ---- A switch node: its selected child's revision at +0x138 (data at +0x140), the switch's at +0x134, the update time at +0x130.
	struct FakeSwitch : FakeNode
	{
		std::uint32_t revisions[8]{};

		explicit FakeSwitch(FakeVtable* vtable) : FakeNode(vtable)
		{
			*reinterpret_cast<std::uint16_t*>(bytes + 0x120) = 8;
			*reinterpret_cast<std::uint32_t**>(bytes + 0x140) = revisions;
			*reinterpret_cast<std::uint16_t*>(bytes + 0x148) = 8;
		}
		std::int32_t& Index() { return *reinterpret_cast<std::int32_t*>(bytes + 0x12C); }
		std::uint32_t& Revision() { return *reinterpret_cast<std::uint32_t*>(bytes + 0x134); }
		float& Time() { return *reinterpret_cast<float*>(bytes + 0x130); }
		std::uint16_t& Flags() { return *reinterpret_cast<std::uint16_t*>(bytes + 0x128); }
	};

	struct SwitchUpdateData
	{
		float time;
		std::uint32_t flags;
	};
	__declspec(noinline) void ChildUpdateDownward(void*, SwitchUpdateData* data, std::uint32_t)
	{
		trace.push_back("child update " + std::to_string(static_cast<int>(data->time)) + " " + std::to_string(data->flags));
	}
	__declspec(noinline) void SetRevisionImpl(void* revisions, std::uint32_t index, const std::uint32_t* revision)
	{
		trace.push_back("set revision");
		(*reinterpret_cast<std::uint32_t**>(static_cast<std::byte*>(revisions) + 0x8))[index] = *revision;
	}
	// NiSwitchNode::OnVisible: the write when the child is stale, then the child's cull.
	__declspec(noinline) void SwitchOnVisibleImpl(void* node, void*, std::int32_t)
	{
		auto* bytes = static_cast<std::byte*>(node);
		const auto index = *reinterpret_cast<std::int32_t*>(bytes + 0x12C);
		auto* revisions = *reinterpret_cast<std::uint32_t**>(bytes + 0x140);
		if (revisions[index] != *reinterpret_cast<std::uint32_t*>(bytes + 0x134)) {
			trace.push_back("engine write");
			revisions[index] = *reinterpret_cast<std::uint32_t*>(bytes + 0x134);
		}
		trace.push_back("cull");
	}

	// ---- A standalone CallHook on a function with every argument kind.
	__declspec(noinline) double Mixed(std::int32_t a, float b, void* c, bool d, std::uint8_t e, float f, std::int64_t g)
	{
		trace.push_back("mixed");
		return a + b + (c ? 1 : 0) + (d ? 10 : 0) + e + f + static_cast<double>(g);
	}
}

int main()
{
	SetEnvironmentVariableW(L"SWF_LOG_PATH", L"NUL");
	image = hooking::GameImage();

	// VtableMatches: a match, a wrong name, an address outside the image.
	FakeVtable& probe = NewVtable(".?AVProbe@@");
	CHECK(hooking::VtableMatches(image, Ref(probe)));
	CHECK(!hooking::VtableMatches(image, { Rva(probe.slots), ".?AVOther@@" }));
	CHECK(!hooking::VtableMatches(image, { static_cast<std::uint32_t>(image.size + 0x1000), ".?AVProbe@@" }));

	// ---- CallHook: arguments as words, the result, PRE/POST scratch.
	{
		using Hook = calls::CallHook<SWF_HOOK_FADE_UPDATE, 77, double(std::int32_t, float, void*, bool, std::uint8_t, float, std::int64_t)>;
		Hook::original = &Mixed;
		Subscribe(SWF_EVENT_CALL(SWF_HOOK_FADE_UPDATE), SWF_PHASE_PRE | SWF_PHASE_POST, [](const SWF_EventHeader* header, uintptr_t* scratch, void*) {
			const auto& event = *reinterpret_cast<const SWF_CallEvent*>(header);
			if (header->phase == SWF_PHASE_PRE)
				scratch[2] = 0xABCD;
			else
				CHECK(scratch[2] == 0xABCD);
			callEvents.push_back(event);
		});
		int marker = 0;
		const double result = Hook::Thunk(-3, 1.5f, &marker, true, 200, -2.0f, -7);
		CHECK(result == -3 + 1.5 + 1 + 10 + 200 - 2.0 - 7);
		CHECK(callEvents.size() == 2 && trace.back() == "mixed");
		const auto& pre = callEvents[0];
		CHECK(pre.header.phase == SWF_PHASE_PRE && pre.hook == SWF_HOOK_FADE_UPDATE && pre.argCount == 7);
		CHECK(pre.args[0] == static_cast<std::uint64_t>(-3ll) && pre.args[1] == std::bit_cast<std::uint32_t>(1.5f));
		CHECK(pre.args[2] == reinterpret_cast<std::uintptr_t>(&marker) && pre.args[3] == 1 && pre.args[4] == 200);
		CHECK(pre.args[5] == std::bit_cast<std::uint32_t>(-2.0f) && pre.args[6] == static_cast<std::uint64_t>(-7ll));
		CHECK(callEvents[1].header.phase == SWF_PHASE_POST && callEvents[1].header.sequence == pre.header.sequence);
		callEvents.clear();
	}

	// ---- Structure: NiNode's slots, one override sharing NiNode's attach, the remove-all.
	FakeVtable& niNode = NewVtable(".?AVNiNode@@");
	FillNodeSlots(niNode);
	FakeVtable& decal = NewVtable(".?AVBGSDecalNode@@");
	FillNodeSlots(decal);
	decal.slots[0x38] = reinterpret_cast<void*>(&DecalDetach2);  // its own detach; the rest are NiNode's
	FakeVtable& particles = NewVtable(".?AVBSParticleSystemManager@@");
	FillNodeSlots(particles);
	FakeVtable& faceGen = NewVtable(".?AVBSFaceGenNiNode@@");
	FillNodeSlots(faceGen);
	FakeVtable& niSwitch = NewVtable(".?AVNiSwitchNode@@");
	FillNodeSlots(niSwitch);
	niSwitch.slots[0x35] = reinterpret_cast<void*>(&SwitchAttach);
	for (std::size_t slot = 0x37; slot <= 0x3C; ++slot)
		niSwitch.slots[slot] = reinterpret_cast<void*>(&SwitchOther);  // stands in for its own edits (one body)

	HookTargets targets{};
	targets.niNode = Ref(niNode);
	targets.nodeOverrides = { Ref(particles), Ref(decal), Ref(faceGen) };
	targets.removeAllChildren = Rva(reinterpret_cast<const void*>(&NodeRemoveAll));
	targets.compactChildren = Rva(reinterpret_cast<const void*>(&CompactList));
	targets.niSwitchNode = Ref(niSwitch);
	targets.scene.refCount = offsetof(FakeChild, count);
	targets.scene.deleteThisSlot = 1;

	// The table names the engine's implementations. A slot holding another function of the image does not match it: the family is
	// left out. A slot another plugin swapped first (its relay outside the image) still leads SWF to the engine's attach.
	targets.niNodeEdits[0] = Rva(reinterpret_cast<const void*>(&NodeAttach));
	targets.niNodeEdits[1] = Rva(reinterpret_cast<const void*>(&NodeDetach2));
	CHECK(!detours::VerifyStructure(image, targets));
	targets.niNodeEdits[1] = Rva(reinterpret_cast<const void*>(&NodeDetach1));
	niNode.slots[0x35] = ForeignRelay(niNode.slots, reinterpret_cast<const void*>(&ForeignAttach));
	CHECK(detours::VerifyStructure(image, targets));
	CHECK(detours::InstallStructure(image, targets));
	CHECK(detours::VerifySwitchStructural(image, targets));
	CHECK(detours::InstallSwitchStructural(image, targets));
	Subscribe(SWF_EVENT_CHILD_ATTACHED, SWF_PHASE_POST, [](const SWF_EventHeader* header, uintptr_t*, void*) {
		childEvents.push_back(*reinterpret_cast<const SWF_ChildEvent*>(header));
	});
	Subscribe(SWF_EVENT_CHILD_DETACHING, SWF_PHASE_POST, [](const SWF_EventHeader* header, uintptr_t*, void*) {
		const auto& event = *reinterpret_cast<const SWF_ChildEvent*>(header);
		// Before the engine's detach: the child is still in the array (or the slot is empty).
		auto* node = NodeOf(event.parent);
		bool present = event.child == nullptr || stranger;
		for (void* child : node->children)
			present |= child == event.child;
		CHECK(present);
		childEvents.push_back(event);
	});
	Subscribe(SWF_EVENT_SWITCH_STRUCTURAL, SWF_PHASE_POST, [](const SWF_EventHeader* header, uintptr_t*, void*) {
		switchEvents.push_back(reinterpret_cast<const SWF_NodeEvent*>(header)->node);
	});

	FakeNode node(&niNode);
	int a = 0, b = 0, c = 0;
	Call(niNode, 0x35, node.Self(), static_cast<void*>(&a), false);
	Call(niNode, 0x35, node.Self(), static_cast<void*>(&b), false);
	CHECK(childEvents.size() == 2 && childEvents[0].header.id == SWF_EVENT_CHILD_ATTACHED && childEvents[1].child == &b && node.children[1] == &b);
	CHECK(trace.size() >= 2 && trace[trace.size() - 2] == "foreign attach" && trace.back() == "attach");
	Call(niNode, 0x39, node.Self(), std::uint32_t(0), static_cast<void*>(nullptr));  // DetachChildAt(0): a
	CHECK(childEvents.size() == 3 && childEvents[2].header.id == SWF_EVENT_CHILD_DETACHING && childEvents[2].child == &a && !node.children[0]);
	Call(niNode, 0x3C, node.Self(), std::uint32_t(1), static_cast<void*>(&c));  // SetAt(1, c) over b
	CHECK(childEvents.size() == 5 && childEvents[3].child == &b && childEvents[4].child == &c && !childEvents[4].unchanged);
	Call(niNode, 0x3C, node.Self(), std::uint32_t(1), static_cast<void*>(&c));  // SetAt(1, c) again
	CHECK(childEvents.size() == 6 && childEvents[5].header.id == SWF_EVENT_CHILD_ATTACHED && childEvents[5].unchanged == 1);
	reinterpret_cast<void (*)(void*)>(&NodeRemoveAll)(node.Self());  // detours the function itself
	CHECK(childEvents.size() == 7 && childEvents[6].child == &c && trace.back() == "removeAll");

	// The decal node's own detach is detoured once; its inherited slots are NiNode's (already hooked).
	childEvents.clear();
	FakeNode decalNode(&decal);
	Call(decal, 0x35, decalNode.Self(), static_cast<void*>(&a), false);
	CHECK(childEvents.size() == 1);
	Call(decal, 0x38, decalNode.Self(), static_cast<void*>(&a));
	// The override's detach, then NiNode's inside it: an override that calls NiNode's reports twice.
	CHECK(childEvents.size() == 3 && childEvents[1].header.id == SWF_EVENT_CHILD_DETACHING && childEvents[2].header.id == SWF_EVENT_CHILD_DETACHING);
	CHECK(trace.back() == "detach1");

	// NiSwitchNode's own edits: the switch event after the inner NiNode edit's.
	childEvents.clear();
	FakeNode switchNode(&niSwitch);
	Call(niSwitch, 0x35, switchNode.Self(), static_cast<void*>(&a), true);
	CHECK(switchEvents.size() == 1 && switchEvents[0] == switchNode.Self() && childEvents.size() == 1);
	Call(niSwitch, 0x38, switchNode.Self(), static_cast<void*>(&a));
	CHECK(switchEvents.size() == 2);

	// ---- Detached: after the engine's edit, only for a child it took out, with the child held until the callbacks are done.
	{
		static std::vector<SWF_ChildEvent> detached;
		Subscribe(SWF_EVENT_CHILD_DETACHED, SWF_PHASE_POST, [](const SWF_EventHeader* header, uintptr_t*, void*) {
			const auto& event = *reinterpret_cast<const SWF_ChildEvent*>(header);
			const auto* child = static_cast<const FakeChild*>(event.child);
			CHECK(child->count > 0 && !child->deleted);
			for (void* left : NodeOf(event.parent)->children)
				CHECK(left != child);
			detached.push_back(event);
			childEvents.push_back(event);
		});
		const auto took = [](const std::vector<const void*>& children) {
			bool same = detached.size() == children.size();
			for (std::size_t i = 0; same && i < children.size(); ++i)
				same = detached[i].child == children[i] && detached[i].header.id == SWF_EVENT_CHILD_DETACHED;
			detached.clear();
			return same;
		};
		FakeNode parent(&niNode);
		FakeChild first, second, third, other;
		for (FakeChild* child : { &first, &second, &third })
			Call(niNode, 0x35, parent.Self(), static_cast<void*>(child), false);
		stranger = true;
		Call(niNode, 0x37, parent.Self(), static_cast<void*>(&other), static_cast<void*>(nullptr));
		stranger = false;
		CHECK(took({}));
		Call(niNode, 0x37, parent.Self(), static_cast<void*>(&first), static_cast<void*>(nullptr));
		CHECK(took({ &first }) && first.count == 1);
		Call(niNode, 0x39, parent.Self(), std::uint32_t(0), static_cast<void*>(nullptr));  // an empty slot
		CHECK(took({}));
		keepsChild = true;
		Call(niNode, 0x3A, parent.Self(), std::uint32_t(1));
		CHECK(took({}) && second.count == 1);
		keepsChild = false;
		Call(niNode, 0x3A, parent.Self(), std::uint32_t(1));
		CHECK(took({ &second }));
		childEvents.clear();
		Call(niNode, 0x3C, parent.Self(), std::uint32_t(2), static_cast<void*>(&second));  // SetAt(2, second) over third
		CHECK(took({ &third }) && childEvents.size() == 3 && childEvents[0].header.id == SWF_EVENT_CHILD_DETACHING &&
			  childEvents[1].header.id == SWF_EVENT_CHILD_DETACHED && childEvents[2].header.id == SWF_EVENT_CHILD_ATTACHED);
		Call(niNode, 0x3C, parent.Self(), std::uint32_t(2), static_cast<void*>(&second));  // again: nothing leaves
		CHECK(took({}));
		Call(niNode, 0x35, parent.Self(), static_cast<void*>(&first), false);
		reinterpret_cast<void (*)(void*)>(&NodeRemoveAll)(parent.Self());
		CHECK(took({ &second, &first }) && second.count == 1);
		// The list's reference was the last: the child goes after the callback, which found it alive.
		Call(niNode, 0x35, parent.Self(), static_cast<void*>(&first), false);
		first.count = 0;
		Call(niNode, 0x39, parent.Self(), std::uint32_t(0), static_cast<void*>(nullptr));
		CHECK(took({ &first }) && first.deleted);
		// An override that calls NiNode's detach: once for each.
		FakeNode decals(&decal);
		Call(decal, 0x35, decals.Self(), static_cast<void*>(&second), false);
		Call(decal, 0x38, decals.Self(), static_cast<void*>(&second));
		CHECK(took({ &second, &second }));
	}

	// ---- Compacted: after the engine closed gaps, only when a child is in another slot for it, and no child edit of its own.
	{
		static std::vector<std::pair<const void*, const void*>> compacted;  // the node, and its first child as the callback saw it
		Subscribe(SWF_EVENT_CHILDREN_COMPACTED, SWF_PHASE_POST, [](const SWF_EventHeader* header, uintptr_t*, void*) {
			void* node = reinterpret_cast<const SWF_NodeEvent*>(header)->node;
			compacted.emplace_back(node, NodeOf(node)->children[0]);
		});
		const auto compact = reinterpret_cast<void (*)(void*)>(&CompactList);
		FakeNode parent(&niNode);
		FakeChild first, second;
		const auto run = [&](std::initializer_list<void*> children) {
			std::ranges::fill(parent.children, nullptr);
			std::ranges::copy(children, parent.children);
			parent.FreeIdx() = static_cast<std::uint16_t>(children.size());
			childEvents.clear();
			compacted.clear();
			compact(parent.bytes + 0x110);
			CHECK(trace.back() == "compact" && childEvents.empty());
		};
		run({});
		CHECK(compacted.empty());
		run({ &first, &second, nullptr });
		CHECK(compacted.empty() && parent.FreeIdx() == 2);
		run({ nullptr, nullptr });
		CHECK(compacted.empty());
		run({ nullptr, &first, nullptr, &second });
		CHECK(compacted.size() == 1 && compacted[0].first == parent.Self() && compacted[0].second == &first && parent.children[1] == &second);
	}

	// ---- Moves: six detoured writers and a patched `call [rax + 0x168]`, in a synthetic region
	// inside an image that also covers this executable (the writers are its functions).
	{
		auto* region = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
		CHECK(region);
		// writer stubs: `mov al, 1; nop x5; ret` (offset 0 is a table's "no address", so they start at 0x100; the last two at 0x600 and 0x800)
		for (const int offset : { 0x100, 0x200, 0x300, 0x600, 0x800 }) {
			std::uint8_t* at = region + offset;
			const std::uint8_t body[] = { 0xB0, 0x01, 0x90, 0x90, 0x90, 0x90, 0x90, 0xC3 };
			std::memcpy(at, body, sizeof(body));
		}
		// Two update passes: `sub rsp, 0x28; mov rax, [rcx]; call [rax + 0x168]; add rsp, 0x28; ret`
		const std::uint8_t pass[] = { 0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x01, 0xFF, 0x90, 0x68, 0x01, 0x00, 0x00, 0x48, 0x83, 0xC4, 0x28, 0xC3 };
		std::memcpy(region + 0x400, pass, sizeof(pass));
		std::memcpy(region + 0x500, pass, sizeof(pass));
		// The multibound node's update: mov dword [rcx + 0xE4], 1.0f; ret
		const std::uint8_t bound[] = { 0xC7, 0x81, 0xE4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F, 0xC3 };
		std::memcpy(region + 0x700, bound, sizeof(bound));
		const hooking::Image regionImage{ reinterpret_cast<std::uintptr_t>(region), 0x1000 };
		HookTargets moves = targets;
		moves.multiBoundUpdate = 0x700;
		moves.animationGraphPlace = 0x100;
		moves.reference3DPosition = 0x200;
		moves.graphAnimation = 0x300;
		moves.animationStart = 0x800;
		moves.projectileUpdate3D = 0x600;
		moves.selectiveUpdateCalls = { 0x407, 0x507 };
		moves.selectiveUpdateBytes = { 0xFF, 0x90, 0x68, 0x01, 0x00, 0x00 };
		CHECK(detours::VerifyMoves(regionImage, moves));
		region[0x507] ^= 0xFF;
		CHECK(!detours::VerifyMoves(regionImage, moves));
		region[0x507] ^= 0xFF;
		Subscribe(SWF_EVENT_MOVED, SWF_PHASE_POST, [](const SWF_EventHeader* header, uintptr_t*, void*) {
			movedEvents.push_back(*reinterpret_cast<const SWF_MovedEvent*>(header));
		});
		CHECK(detours::InstallMoves(regionImage, moves));
		int reference = 0;
		CHECK(reinterpret_cast<bool (*)(void*)>(region + 0x100)(&reference));
		reinterpret_cast<void (*)(void*, bool)>(region + 0x200)(&reference, true);
		reinterpret_cast<void (*)(void*)>(region + 0x300)(&reference);
		CHECK(movedEvents.size() == 3 && movedEvents[0].writer == SWF_MOVE_ANIMATION_GRAPH_PLACE && movedEvents[1].writer == SWF_MOVE_REFERENCE_3D_POSITION &&
			  movedEvents[2].writer == SWF_MOVE_GRAPH_ANIMATION && movedEvents[2].key == &reference);

		// The update pass: the node's slot 0x2D runs, then its reference (userData) is the key, or the node without one.
		static int updates = 0;
		FakeVtable& updatable = NewVtable(".?AVUpdatable@@");
		updatable.slots[0x2D] = reinterpret_cast<void*>(+[](void*, void*, std::uint32_t) { ++updates; });
		FakeNode mover(&updatable);
		mover.UserData() = &reference;
		reinterpret_cast<void (*)(void*)>(region + 0x400)(mover.Self());
		CHECK(updates == 1 && movedEvents.size() == 4 && movedEvents[3].writer == SWF_MOVE_SELECTIVE_UPDATE && movedEvents[3].key == &reference &&
			  movedEvents[3].keyKind == SWF_MOVED_KEY_REFERENCE);
		mover.UserData() = nullptr;
		reinterpret_cast<void (*)(void*)>(region + 0x400)(mover.Self());
		CHECK(updates == 2 && movedEvents.size() == 5 && movedEvents[4].key == mover.Self() && movedEvents[4].keyKind == SWF_MOVED_KEY_NODE);
		reinterpret_cast<void (*)(void*)>(region + 0x500)(mover.Self());
		CHECK(updates == 3 && movedEvents.size() == 6 && movedEvents[5].writer == SWF_MOVE_SELECTIVE_UPDATE);

		// A multibound node's bound: only a write that changes it.
		static std::vector<void*> bounds;
		Subscribe(SWF_EVENT_MULTIBOUND_MOVED, SWF_PHASE_POST, [](const SWF_EventHeader* header, uintptr_t*, void*) {
			bounds.push_back(reinterpret_cast<const SWF_NodeEvent*>(header)->node);
		});
		reinterpret_cast<void (*)(void*)>(region + 0x700)(mover.Self());
		CHECK(bounds.size() == 1 && bounds[0] == mover.Self());
		reinterpret_cast<void (*)(void*)>(region + 0x700)(mover.Self());
		CHECK(bounds.size() == 1);

		// A projectile's world update: the projectile is the key.
		reinterpret_cast<void (*)(void*)>(region + 0x600)(&reference);
		CHECK(movedEvents.size() == 7 && movedEvents[6].writer == SWF_MOVE_PROJECTILE_3D && movedEvents[6].key == &reference &&
			  movedEvents[6].keyKind == SWF_MOVED_KEY_REFERENCE);

		// An animation start on a model: the reference is the key, whatever the model, and the engine's result is kept.
		int model = 0;
		CHECK(reinterpret_cast<bool (*)(void*, void*)>(region + 0x800)(&reference, &model));
		CHECK(movedEvents.size() == 8 && movedEvents[7].writer == SWF_MOVE_ANIMATION_START && movedEvents[7].key == &reference &&
			  movedEvents[7].keyKind == SWF_MOVED_KEY_REFERENCE);
	}

	// ---- Fade calls: a detoured slot implementation and four functions.
	FakeVtable& fadeNode = NewVtable(".?AVBSFadeNode@@");
	fadeNode.slots[0x34] = reinterpret_cast<void*>(&FadeOnVisibleImpl);
	targets.fadeNode = Ref(fadeNode);
	targets.functions[SWF_HOOK_FADE_UPDATE] = Rva(reinterpret_cast<const void*>(&FadeUpdateImpl));
	targets.functions[SWF_HOOK_FADE_LOD_LEVEL] = Rva(reinterpret_cast<const void*>(&FadeLodLevelImpl));
	targets.functions[SWF_HOOK_FADE_SET_RANGE] = Rva(reinterpret_cast<const void*>(&FadeSetRangeImpl));
	targets.functions[SWF_HOOK_FADE_SET_LOD_TYPE] = Rva(reinterpret_cast<const void*>(&FadeSetLodTypeImpl));
	targets.functions[SWF_HOOK_FADE_SNAP] = Rva(reinterpret_cast<const void*>(&FadeSnapImpl));
	CHECK(detours::VerifyCalls(SWF_CAP_FADE_CALLS, image, targets));
	CHECK(detours::InstallCalls(SWF_CAP_FADE_CALLS, image, targets));
	callEvents.clear();
	auto record = [](const SWF_EventHeader* header, uintptr_t*, void*) { callEvents.push_back(*reinterpret_cast<const SWF_CallEvent*>(header)); };
	for (std::uint32_t hook = SWF_HOOK_FADE_ON_VISIBLE; hook <= SWF_HOOK_FADE_SET_LOD_TYPE; ++hook)
		if (hook != SWF_HOOK_FADE_UPDATE)  // already subscribed (both phases) above
			Subscribe(SWF_EVENT_CALL(hook), SWF_PHASE_POST, record);
	FakeNode fade(&fadeNode);
	Call(fadeNode, 0x34, fade.Self(), static_cast<void*>(nullptr), std::int32_t(-2));
	CHECK(trace.back() == "onVisible -2" && callEvents.size() == 1 && callEvents[0].hook == SWF_HOOK_FADE_ON_VISIBLE && callEvents[0].args[2] == static_cast<std::uint64_t>(-2ll));
	const auto update = reinterpret_cast<std::uint64_t (*)(void*, float, void*)>(&FadeUpdateImpl);
	CHECK(update(fade.Self(), 0.25f, nullptr) == 25);
	CHECK(callEvents.size() == 3 && callEvents[2].hook == SWF_HOOK_FADE_UPDATE && callEvents[2].result == 25 &&
		  callEvents[2].args[1] == std::bit_cast<std::uint32_t>(0.25f));
	reinterpret_cast<void (*)(void*, std::uint8_t)>(&FadeSetLodTypeImpl)(fade.Self(), 6);
	CHECK(trace.back() == "lodType 6" && callEvents.back().hook == SWF_HOOK_FADE_SET_LOD_TYPE && callEvents.back().args[1] == 6);

	// ---- Material calls: two controllers and 14 material vtables, slots swapped; each swapped slot
	// calls its own vtable's original.
	FakeVtable& floatController = NewVtable(".?AVFloatController@@");
	floatController.slots[0x27] = reinterpret_cast<void*>(&FloatUpdate);
	FakeVtable& colorController = NewVtable(".?AVColorController@@");
	colorController.slots[0x27] = reinterpret_cast<void*>(&ColorUpdate);
	targets.floatController = Ref(floatController);
	targets.colorController = Ref(colorController);
	FakeVtable& testRefController = NewVtable(".?AVTestRefController@@");
	testRefController.slots[0x27] = reinterpret_cast<void*>(&TestRefUpdate);
	targets.alphaTestRefController = Ref(testRefController);
	FillMaterials(targets, std::make_integer_sequence<int, 14>{});
	targets.functions[SWF_HOOK_WATER_NORMALS_UPDATE] = Rva(reinterpret_cast<const void*>(&WaterNormalsUpdateImpl));
	CHECK(detours::VerifyCalls(SWF_CAP_MATERIAL_CALLS, image, targets));
	CHECK(detours::InstallCalls(SWF_CAP_MATERIAL_CALLS, image, targets));
	for (std::uint32_t hook = SWF_HOOK_FLOAT_CONTROLLER_UPDATE; hook <= SWF_HOOK_MATERIAL_RECEIVE_VALUES; ++hook)
		Subscribe(SWF_EVENT_CALL(hook), SWF_PHASE_POST, record);
	Subscribe(SWF_EVENT_CALL(SWF_HOOK_WATER_NORMALS_UPDATE), SWF_PHASE_POST, record);
	Subscribe(SWF_EVENT_CALL(SWF_HOOK_ALPHA_TEST_REF_CONTROLLER_UPDATE), SWF_PHASE_POST, record);
	callEvents.clear();
	Call(testRefController, 0x27, static_cast<void*>(&a), static_cast<void*>(nullptr));
	CHECK(trace.back() == "test ref" && callEvents.back().hook == SWF_HOOK_ALPHA_TEST_REF_CONTROLLER_UPDATE);
	Call(floatController, 0x27, static_cast<void*>(&a), static_cast<void*>(nullptr));
	CHECK(trace.back() == "float" && callEvents.back().hook == SWF_HOOK_FLOAT_CONTROLLER_UPDATE);
	reinterpret_cast<void (*)(void*)>(&WaterNormalsUpdateImpl)(&a);
	CHECK(trace.back() == "water normals" && callEvents.back().hook == SWF_HOOK_WATER_NORMALS_UPDATE &&
		  callEvents.back().args[0] == reinterpret_cast<std::uintptr_t>(&a));
	for (int v = 0; v < 14; ++v) {
		auto& vtable = vtables[nextVtable - 14 + v];
		Call(vtable, 0x09, static_cast<void*>(&a));
		CHECK(trace.back() == "clear " + std::to_string(v) && callEvents.back().hook == SWF_HOOK_MATERIAL_CLEAR_TEXTURES && callEvents.back().args[0] == reinterpret_cast<std::uintptr_t>(&a));
		Call(vtable, 0x0A, static_cast<void*>(&a), true, false, true, false, true);
		CHECK(trace.back() == "receive " + std::to_string(v) + "e" && callEvents.back().argCount == 6 && callEvents.back().args[5] == 1);
	}

	// ---- Tree animation calls: the remove's filter vetoes the call and both its events.
	{
		targets.functions[SWF_HOOK_TREE_ANIM_ADD] = Rva(reinterpret_cast<const void*>(&AnimAdd));
		targets.functions[SWF_HOOK_TREE_ANIM_REMOVE] = Rva(reinterpret_cast<const void*>(&AnimRemove));
		targets.functions[SWF_HOOK_TREE_ANIM_CLEAR] = Rva(reinterpret_cast<const void*>(&AnimClear));
		CHECK(detours::VerifyCalls(SWF_CAP_TREE_ANIM_CALLS, image, targets));
		CHECK(detours::InstallCalls(SWF_CAP_TREE_ANIM_CALLS, image, targets));
		for (std::uint32_t hook = SWF_HOOK_TREE_ANIM_ADD; hook <= SWF_HOOK_TREE_ANIM_CLEAR; ++hook)
			Subscribe(SWF_EVENT_CALL(hook), SWF_PHASE_POST, record);
		static void* held = nullptr;
		dispatch::Entry filter;
		filter.filter = [](const SWF_EventHeader* header, void*) -> std::int32_t {
			const auto& event = *reinterpret_cast<const SWF_CallEvent*>(header);
			CHECK(header->id == SWF_FILTER_CALL(SWF_HOOK_TREE_ANIM_REMOVE) && event.argCount == 2);
			return reinterpret_cast<void*>(event.args[1]) == held;
		};
		SWF_Subscription subscription = 0;
		CHECK(dispatch::Filters().Add(SWF_FILTER_CALL(SWF_HOOK_TREE_ANIM_REMOVE), filter, &subscription) == SWF_OK);
		callEvents.clear();
		int manager = 0, kept = 0, other = 0;
		held = &kept;
		const auto remove = reinterpret_cast<std::uint64_t (*)(void*, void*)>(&AnimRemove);
		trace.clear();
		CHECK(remove(&manager, &kept) == 0 && trace.empty() && callEvents.empty());
		CHECK(remove(&manager, &other) == 7 && trace.back() == "anim remove" && callEvents.size() == 1 && callEvents[0].result == 7);
		reinterpret_cast<void (*)(void*, void*, std::uint64_t, std::uint64_t)>(&AnimAdd)(&manager, &kept, 1, 2);
		CHECK(trace.back() == "anim add 1" && callEvents.back().hook == SWF_HOOK_TREE_ANIM_ADD && callEvents.back().args[3] == 2);
		CHECK(reinterpret_cast<std::uint64_t (*)(void*, std::uint64_t, std::uint64_t, std::uint64_t)>(&AnimClear)(&manager, 0, 0, 0) == 9);
		CHECK(callEvents.back().hook == SWF_HOOK_TREE_ANIM_CLEAR && callEvents.back().result == 9);
		CHECK(dispatch::Filters().Remove(subscription) == SWF_OK);
		CHECK(remove(&manager, &kept) == 7);
	}

	// ---- LOD segment calls: hooked at their call sites, in a synthetic region; a site that calls another function of the image
	// leaves the family out, and one another plugin rewrote first (to code outside the image) is chained: SWF's thunk calls the
	// plugin's hook, which calls the writer.
	{
		auto* region = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
		CHECK(region);
		// The writers: `ret`. Each caller: `sub rsp, 0x28; call writer; add rsp, 0x28; ret`, its call at +4.
		const std::uint32_t writers[] = { 0x300, 0x100, 0x200 };  // not 0: a table's "no address"
		for (const auto writer : writers)
			region[writer] = 0xC3;
		auto call = [&](std::uint32_t site, std::uint32_t to) {
			const std::uint8_t frame[] = { 0x48, 0x83, 0xEC, 0x28 }, unframe[] = { 0x48, 0x83, 0xC4, 0x28, 0xC3 };
			std::memcpy(region + site - 4, frame, sizeof(frame));
			region[site] = 0xE8;
			const auto displacement = static_cast<std::int32_t>(static_cast<std::int64_t>(to) - (site + 5));
			std::memcpy(region + site + 1, &displacement, 4);
			std::memcpy(region + site + 5, unframe, sizeof(unframe));
		};
		call(0x404, writers[0]);
		call(0x424, writers[1]);
		call(0x444, writers[2]);
		call(0x464, writers[2]);
		const hooking::Image regionImage{ reinterpret_cast<std::uintptr_t>(region), 0x1000 };
		HookTargets lod{};
		lod.functions[SWF_HOOK_LOD_SEGMENT_SHOW] = writers[0];
		lod.functions[SWF_HOOK_LOD_SEGMENT_HIDE] = writers[1];
		lod.functions[SWF_HOOK_LOD_SEGMENT_SHOW_ALL] = writers[2];
		lod.callSites[SWF_HOOK_LOD_SEGMENT_SHOW] = { { 0x404 }, 1 };
		lod.callSites[SWF_HOOK_LOD_SEGMENT_HIDE] = { { 0x424 }, 1 };
		lod.callSites[SWF_HOOK_LOD_SEGMENT_SHOW_ALL] = { { 0x444, 0x464 }, 2 };
		call(0x464, writers[1]);
		CHECK(!detours::VerifyCalls(SWF_CAP_LOD_SEGMENT_CALLS, regionImage, lod));
		static void (*writer)(void*) = nullptr;
		writer = reinterpret_cast<void (*)(void*)>(region + writers[2]);
		const void* relay = ForeignRelay(region, reinterpret_cast<const void*>(+[](void* shape) { trace.push_back("foreign showAll"), writer(shape); }));
		const auto displacement = static_cast<std::int32_t>(reinterpret_cast<std::intptr_t>(relay) - reinterpret_cast<std::intptr_t>(region + 0x464 + 5));
		std::memcpy(region + 0x464 + 1, &displacement, sizeof(displacement));
		CHECK(detours::VerifyCalls(SWF_CAP_LOD_SEGMENT_CALLS, regionImage, lod));
		CHECK(detours::InstallCalls(SWF_CAP_LOD_SEGMENT_CALLS, regionImage, lod));
		for (std::uint32_t hook = SWF_HOOK_LOD_SEGMENT_SHOW; hook <= SWF_HOOK_LOD_SEGMENT_SHOW_ALL; ++hook)
			Subscribe(SWF_EVENT_CALL(hook), SWF_PHASE_POST, record);
		callEvents.clear();
		int shape = 0;
		reinterpret_cast<void (*)(void*, std::uint64_t)>(region + 0x400)(&shape, 3);
		reinterpret_cast<void (*)(void*, std::uint64_t)>(region + 0x420)(&shape, 4);
		reinterpret_cast<void (*)(void*)>(region + 0x440)(&shape);
		trace.clear();
		reinterpret_cast<void (*)(void*)>(region + 0x460)(&shape);
		CHECK(trace.size() == 1 && trace[0] == "foreign showAll");
		CHECK(callEvents.size() == 4 && callEvents[0].hook == SWF_HOOK_LOD_SEGMENT_SHOW && callEvents[0].args[1] == 3);
		CHECK(callEvents[1].hook == SWF_HOOK_LOD_SEGMENT_HIDE && callEvents[1].args[1] == 4 && callEvents[1].args[0] == reinterpret_cast<std::uintptr_t>(&shape));
		CHECK(callEvents[2].hook == SWF_HOOK_LOD_SEGMENT_SHOW_ALL && callEvents[3].hook == SWF_HOOK_LOD_SEGMENT_SHOW_ALL);
		// The writers themselves, called directly, are not hooked.
		reinterpret_cast<void (*)(void*)>(region + writers[2])(&shape);
		CHECK(callEvents.size() == 4);
	}

	// Loaded 3D: the event comes before the store, with the object still unstored, and a null result fires nothing. The store runs
	// either way and its return value comes back.
	{
		auto* region = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
		CHECK(region);
		// The assignment at 0x100: mov [rcx], rdx; mov rax, rcx; ret.
		const std::uint8_t assign[] = { 0x48, 0x89, 0x11, 0x48, 0x89, 0xC8, 0xC3 };
		std::memcpy(region + 0x100, assign, sizeof(assign));
		// The task's step at 0x200: sub rsp, 0x28; call assign; add rsp, 0x28; ret.
		const std::uint8_t step[] = { 0x48, 0x83, 0xEC, 0x28, 0xE8, 0xF7, 0xFE, 0xFF, 0xFF, 0x48, 0x83, 0xC4, 0x28, 0xC3 };
		std::memcpy(region + 0x200, step, sizeof(step));
		const hooking::Image regionImage{ reinterpret_cast<std::uintptr_t>(region), 0x1000 };
		HookTargets load{};
		load.loaded3DAssign = 0x180;
		load.loaded3DStore = 0x204;
		CHECK(!detours::VerifyCalls(SWF_CAP_LOADED_3D, regionImage, load));  // the site calls another function
		load.loaded3DAssign = 0x100;
		CHECK(detours::VerifyCalls(SWF_CAP_LOADED_3D, regionImage, load));
		CHECK(detours::InstallCalls(SWF_CAP_LOADED_3D, regionImage, load));
		static void* slot = nullptr;
		static std::vector<std::pair<void*, void*>> seen;  // the event's object, and the slot as the callback saw it
		Subscribe(SWF_EVENT_3D_LOADED, SWF_PHASE_POST,
			+[](const SWF_EventHeader* event, std::uintptr_t*, void*) { seen.emplace_back(reinterpret_cast<const SWF_Loaded3DEvent*>(event)->object, slot); });
		const auto store = reinterpret_cast<void* (*)(void*, void*)>(region + 0x200);
		int object = 0;
		CHECK(store(&slot, &object) == &slot && slot == &object);
		CHECK(seen.size() == 1 && seen[0].first == &object && seen[0].second == nullptr);
		CHECK(store(&slot, nullptr) == &slot && slot == nullptr);
		CHECK(seen.size() == 1);
	}

	// ---- Switch child calls: OnVisible's write, made by SWF between the events when something follows it; the same write from
	// SWF_Api::Write.
	{
		FakeVtable& switchVtable = NewVtable(".?AVNiSwitchNode@@");
		switchVtable.slots[0x34] = reinterpret_cast<void*>(&SwitchOnVisibleImpl);
		FakeVtable& childVtable = NewVtable(".?AVSwitchChild@@");
		childVtable.slots[0x2C] = reinterpret_cast<void*>(&ChildUpdateDownward);
		HookTargets switches{};
		switches.niSwitchNode = Ref(switchVtable);
		CHECK(!detours::VerifyCalls(SWF_CAP_SWITCH_CHILD_CALLS, image, switches));  // no revision store
		int unbound = 0;
		CHECK(writes::Write(SWF_WRITE_SWITCH_CHILD_CURRENT, &unbound, 0) == SWF_E_UNSUPPORTED);  // the family is not installed
		switches.switchSetRevision = Rva(reinterpret_cast<const void*>(&SetRevisionImpl));
		CHECK(detours::VerifyCalls(SWF_CAP_SWITCH_CHILD_CALLS, image, switches));
		CHECK(detours::InstallCalls(SWF_CAP_SWITCH_CHILD_CALLS, image, switches));
		CHECK(detours::CallFamilyOf(SWF_HOOK_SWITCH_CHILD_UPDATE) == SWF_CAP_SWITCH_CHILD_CALLS);

		FakeSwitch lodSwitch(&switchVtable);
		std::uintptr_t child[1] = { reinterpret_cast<std::uintptr_t>(childVtable.slots) };
		lodSwitch.children[2] = child;
		lodSwitch.Index() = 2;
		lodSwitch.Revision() = 5;
		lodSwitch.Time() = 3.0f;
		lodSwitch.Flags() = 0x2;
		const auto onVisible = [&] { Call(switchVtable, 0x34, lodSwitch.Self(), static_cast<void*>(nullptr), std::int32_t(0)); };

		// Nothing follows the hook: the engine makes its own write.
		trace.clear();
		onVisible();
		CHECK((trace == std::vector<std::string>{ "engine write", "cull" }) && lodSwitch.revisions[2] == 5);

		static std::vector<SWF_CallEvent> seen;
		static std::vector<std::uint32_t> revisionAt;  // the child's revision as each phase saw it
		static FakeSwitch* watched = nullptr;
		watched = &lodSwitch;
		Subscribe(SWF_EVENT_CALL(SWF_HOOK_SWITCH_CHILD_UPDATE), SWF_PHASE_PRE | SWF_PHASE_POST, +[](const SWF_EventHeader* event, std::uintptr_t*, void*) {
			seen.push_back(*reinterpret_cast<const SWF_CallEvent*>(event));
			revisionAt.push_back(watched->revisions[2]);
		});
		// A current child: no write, no event.
		trace.clear();
		onVisible();
		CHECK((trace == std::vector<std::string>{ "cull" }) && seen.empty());
		// A new selection: SWF's write, between the events, and the engine finds the child current.
		lodSwitch.Revision() = 6;
		trace.clear();
		onVisible();
		CHECK((trace == std::vector<std::string>{ "set revision", "child update 3 1", "cull" }) && lodSwitch.revisions[2] == 6);
		CHECK(seen.size() == 2 && seen[0].header.phase == SWF_PHASE_PRE && seen[1].header.phase == SWF_PHASE_POST);
		CHECK(seen[0].hook == SWF_HOOK_SWITCH_CHILD_UPDATE && seen[0].argCount == 3 && seen[0].args[0] == reinterpret_cast<std::uintptr_t>(lodSwitch.Self()) &&
			  seen[0].args[1] == reinterpret_cast<std::uintptr_t>(child) && seen[0].args[2] == 2);
		CHECK((revisionAt == std::vector<std::uint32_t>{ 5, 6 }));

		// A plugin's write: SWF_EVENT_SCENE_WRITE around the same events.
		static std::vector<SWF_SceneWriteEvent> writes;
		Subscribe(SWF_EVENT_SCENE_WRITE, SWF_PHASE_PRE | SWF_PHASE_POST,
			+[](const SWF_EventHeader* event, std::uintptr_t*, void*) { writes.push_back(*reinterpret_cast<const SWF_SceneWriteEvent*>(event)); });
		seen.clear();
		revisionAt.clear();
		lodSwitch.Revision() = 7;
		trace.clear();
		CHECK(writes::Write(SWF_WRITE_SWITCH_CHILD_CURRENT, lodSwitch.Self(), 1) == SWF_E_INVALID);
		CHECK(writes::Write(SWF_WRITE_SWITCH_CHILD_CURRENT, lodSwitch.Self(), 0) == SWF_OK);
		CHECK((trace == std::vector<std::string>{ "set revision", "child update 3 1" }) && lodSwitch.revisions[2] == 7);
		CHECK(seen.size() == 2 && (revisionAt == std::vector<std::uint32_t>{ 6, 7 }));
		CHECK(writes.size() == 2 && writes[0].header.phase == SWF_PHASE_PRE && writes[0].kind == SWF_WRITE_SWITCH_CHILD_CURRENT &&
			  writes[0].object == lodSwitch.Self() && writes[0].before == 6 && writes[0].after == 7 && writes[1].header.phase == SWF_PHASE_POST);
		CHECK(writes::Write(SWF_WRITE_SWITCH_CHILD_CURRENT, lodSwitch.Self(), 0) == SWF_OK);  // current: nothing fired
		CHECK(writes.size() == 2 && seen.size() == 2);
		// No selection: nothing to bring up to date.
		lodSwitch.Index() = -1;
		CHECK(writes::Write(SWF_WRITE_SWITCH_CHILD_CURRENT, lodSwitch.Self(), 0) == SWF_OK && writes.size() == 2);
	}

	std::puts("detour families: all checks passed");
	return 0;
}
