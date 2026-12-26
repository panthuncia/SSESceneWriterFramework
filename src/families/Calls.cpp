// The call families: engine functions hooked as SWF_EVENT_CALL(hook), PRE and POST with their
// arguments. Signatures are the engine's, with engine types as pointers.
#include "families/AlwaysRender.h"
#include "families/CallHook.h"
#include "families/DetourFamilies.h"
#include "families/SwitchChild.h"

#include "core/Log.h"
#include "hooking/Hooks.h"

#include <algorithm>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

namespace swf::inline SWF_NAMESPACE::detours
{
	namespace
	{
		template <std::uint32_t H, class Signature, std::uint32_t Instance = 0>
		using Hook = calls::CallHook<H, Instance, Signature>;

		using FadeOnVisible = Hook<SWF_HOOK_FADE_ON_VISIBLE, void(void*, void*, std::int32_t)>;
		using FadeUpdate = Hook<SWF_HOOK_FADE_UPDATE, std::uint64_t(void*, float, void*)>;
		using FadeLodLevel = Hook<SWF_HOOK_FADE_LOD_LEVEL, void(void*, float)>;
		using FadeSetRange = Hook<SWF_HOOK_FADE_SET_RANGE, void(void*, float, float)>;
		using FadeSetLodType = Hook<SWF_HOOK_FADE_SET_LOD_TYPE, void(void*, std::uint8_t)>;
		using FadeSnap = Hook<SWF_HOOK_FADE_SNAP, std::uint64_t(void*, void*)>;

		using CellPlaceReference = Hook<SWF_HOOK_CELL_PLACE_REFERENCE, void(void*, void*)>;
		using CellPlaceReferenceAt = Hook<SWF_HOOK_CELL_PLACE_REFERENCE_AT, void*(void*, void*, bool)>;
		using RigidBodyMotionType = Hook<SWF_HOOK_RIGID_BODY_MOTION_TYPE, void(void*, std::uint32_t, std::uint32_t, std::uint32_t)>;
		using ReleaseCollisionObject = Hook<SWF_HOOK_RELEASE_COLLISION_OBJECT, void(void*)>;
		using SetCollisionObject = Hook<SWF_HOOK_SET_COLLISION_OBJECT, void(void*, void*)>;
		using PrependController = Hook<SWF_HOOK_PREPEND_CONTROLLER, void(void*, void*)>;
		using RemoveController = Hook<SWF_HOOK_REMOVE_CONTROLLER, void(void*, void*)>;
		using HavokNodeTransform = Hook<SWF_HOOK_HAVOK_NODE_TRANSFORM, void(void*, const void*)>;
		using DismemberPartition = Hook<SWF_HOOK_DISMEMBER_PARTITION, void(void*, std::uint16_t, bool)>;
		using DismemberShowAll = Hook<SWF_HOOK_DISMEMBER_SHOW_ALL, void(void*, const char*)>;
		using BipedDismemberPartitions = Hook<SWF_HOOK_BIPED_DISMEMBER_PARTITIONS, void(void*, void*, void*, std::int32_t, bool)>;
		using HavokInit = Hook<SWF_HOOK_HAVOK_INIT, void(void*, void*, void*)>;
		using ReferenceDisable = Hook<SWF_HOOK_REFERENCE_DISABLE, bool(void*, bool, bool, void*, std::uint32_t)>;
		using EnableCommand = Hook<SWF_HOOK_ENABLE_COMMAND, bool(void*, void*, void*, void*, void*, void*, void*, void*)>;
		using DisableCommand = Hook<SWF_HOOK_DISABLE_COMMAND, bool(void*, void*, void*, void*, void*, void*, void*, void*)>;
		using ReferenceEnable = Hook<SWF_HOOK_REFERENCE_ENABLE, bool(void*, bool, bool, void*, std::uint32_t)>;
		using AnimatedCellObjects = Hook<SWF_HOOK_ANIMATED_CELL_OBJECTS, void(void*)>;
		using ParticlesJob = Hook<SWF_HOOK_PARTICLES_JOB, void()>;
		using UpdateCellNode = Hook<SWF_HOOK_UPDATE_CELL_NODE, void(void*)>;
		using AddLight = Hook<SWF_HOOK_ADD_LIGHT, void*(void*, void*, const void*)>;
		using AddBSLight = Hook<SWF_HOOK_ADD_BSLIGHT, void(void*, void*)>;
		using RemoveLight = Hook<SWF_HOOK_REMOVE_LIGHT, void(void*, const void*)>;
		using ObjectUpdate = Hook<SWF_HOOK_OBJECT_UPDATE, void(void*, void*)>;
		using ProcessQueuedLights = Hook<SWF_HOOK_PROCESS_QUEUED_LIGHTS, void(void*)>;
		using CellLightColors = Hook<SWF_HOOK_CELL_LIGHT_COLORS, void(void*, float)>;
		using CellPlace3D = Hook<SWF_HOOK_CELL_PLACE_3D, void(void*, void*, bool, bool)>;

		using PortalGraphCommit = always_render::ListHook<SWF_HOOK_PORTAL_GRAPH_COMMIT, void(void*)>;
		using PortalGraphAdd = always_render::ListHook<SWF_HOOK_PORTAL_GRAPH_ADD, void(void*, void*)>;
		using PortalGraphRemove = always_render::ListHook<SWF_HOOK_PORTAL_GRAPH_REMOVE, void(void*, void*)>;
		using PortalGraphDestroy = always_render::ListHook<SWF_HOOK_PORTAL_GRAPH_DESTROY, void(void*)>;

		using PropertySetFlags = Hook<SWF_HOOK_PROPERTY_SET_FLAGS, void(void*, std::uint8_t, bool)>;
		using PropertySetMaterial = Hook<SWF_HOOK_PROPERTY_SET_MATERIAL, void(void*, void*, bool)>;
		using LightingSetMaterialAlpha = Hook<SWF_HOOK_LIGHTING_SET_MATERIAL_ALPHA, void(void*, float)>;
		using LightingGetRenderPasses = Hook<SWF_HOOK_LIGHTING_GET_RENDER_PASSES, void*(void*, void*, std::uint32_t, void*)>;
		using LightingAcceptsEffectData = Hook<SWF_HOOK_LIGHTING_ACCEPTS_EFFECT_DATA, bool(void*)>;
		using PropertiesSetFlag = Hook<SWF_HOOK_PROPERTIES_SET_FLAG, std::uint64_t(void*, std::uint32_t, bool, bool)>;
		using PropertiesSetFadeNode = Hook<SWF_HOOK_PROPERTIES_SET_FADE_NODE, void(void*, void*)>;
		using PropertiesProjectedUV = Hook<SWF_HOOK_PROPERTIES_PROJECTED_UV, std::uint64_t(void*, void*)>;
		using SetExternalEmittance = Hook<SWF_HOOK_SET_EXTERNAL_EMITTANCE, std::uint64_t(void*, void*)>;
		using SkySetColor = Hook<SWF_HOOK_SKY_SET_COLOR, void(void*, void*, void*, float)>;
		using SetRefraction = Hook<SWF_HOOK_SET_REFRACTION, void(void*, bool, float, bool)>;
		using WaterAdd = Hook<SWF_HOOK_WATER_ADD, void(void*, void*, void*, float, const void*, bool, bool)>;
		using WaterFlowmap = Hook<SWF_HOOK_WATER_FLOWMAP, void(void*, void*, void*)>;

		using GeometryAttachAlpha = Hook<SWF_HOOK_GEOMETRY_ATTACH_ALPHA, void(void*, void*)>;
		using AlphasSetThreshold = Hook<SWF_HOOK_ALPHAS_SET_THRESHOLD, std::uint64_t(void*, void*)>;
		using FloraHarvestAlphas = Hook<SWF_HOOK_FLORA_HARVEST_ALPHAS, std::uint64_t(void*, const bool*)>;
		using WeaponBloodGeometry = Hook<SWF_HOOK_WEAPON_BLOOD_GEOMETRY, std::uint64_t(void*, void*)>;
		using LandSetupProperties = Hook<SWF_HOOK_LAND_SETUP_PROPERTIES, std::uint64_t(void*)>;
		using LandBlendParams = Hook<SWF_HOOK_LAND_BLEND_PARAMS, void(void*)>;

		using FloatControllerUpdate = Hook<SWF_HOOK_FLOAT_CONTROLLER_UPDATE, void(void*, void*)>;
		using ColorControllerUpdate = Hook<SWF_HOOK_COLOR_CONTROLLER_UPDATE, void(void*, void*)>;
		template <std::uint32_t V>
		using MaterialCopyMembers = Hook<SWF_HOOK_MATERIAL_COPY_MEMBERS, void(void*, void*), V>;
		template <std::uint32_t V>
		using MaterialLoadTextureSet = Hook<SWF_HOOK_MATERIAL_LOAD_TEXTURE_SET, void(void*, std::uint64_t, void*), V>;
		template <std::uint32_t V>
		using MaterialClearTextures = Hook<SWF_HOOK_MATERIAL_CLEAR_TEXTURES, void(void*), V>;
		template <std::uint32_t V>
		using MaterialReceiveValues = Hook<SWF_HOOK_MATERIAL_RECEIVE_VALUES, void(void*, bool, bool, bool, bool, bool), V>;
		using WaterNormalsUpdate = Hook<SWF_HOOK_WATER_NORMALS_UPDATE, void(void*)>;
		using AlphaTestRefControllerUpdate = Hook<SWF_HOOK_ALPHA_TEST_REF_CONTROLLER_UPDATE, void(void*, void*)>;

		template <std::uint32_t V>
		using ActorSetAlpha = Hook<SWF_HOOK_ACTOR_SET_ALPHA, void(void*, float), V>;
		using ActorUpdate3DPosition = Hook<SWF_HOOK_ACTOR_UPDATE_3D_POSITION, void(void*)>;
		using ActorSkyCellSkin = Hook<SWF_HOOK_ACTOR_SKY_CELL_SKIN, std::uint64_t(void*)>;
		using ActorRagdollJob = Hook<SWF_HOOK_ACTOR_RAGDOLL_JOB, void(void*)>;

		template <std::uint32_t V>
		using DecalArrayEdit = Hook<SWF_HOOK_DECAL_ARRAY_EDIT, void(void*, void*, void*, void*), V>;

		// The site-hooked ones: one instance per call site, each calling on to what its site called.
		template <std::uint32_t V>
		using LodSegmentShow = Hook<SWF_HOOK_LOD_SEGMENT_SHOW, void(void*, std::uint64_t), V>;
		template <std::uint32_t V>
		using LodSegmentHide = Hook<SWF_HOOK_LOD_SEGMENT_HIDE, void(void*, std::uint64_t), V>;
		template <std::uint32_t V>
		using LodSegmentShowAll = Hook<SWF_HOOK_LOD_SEGMENT_SHOW_ALL, void(void*), V>;

		template <std::uint32_t V>
		using TreeLodRefill = Hook<SWF_HOOK_TREE_LOD_REFILL, void(void*, void*), V>;
		using InstanceAddGroup = Hook<SWF_HOOK_INSTANCE_ADD_GROUP, std::uint32_t(void*, std::uint32_t, const std::uint16_t*, std::uint32_t, float)>;
		using InstanceRemoveGroup = Hook<SWF_HOOK_INSTANCE_REMOVE_GROUP, void(void*, std::uint32_t)>;

		using TreeAnimAdd = Hook<SWF_HOOK_TREE_ANIM_ADD, void(void*, void*, std::uint64_t, std::uint64_t)>;
		using TreeAnimRemove = Hook<SWF_HOOK_TREE_ANIM_REMOVE, std::uint64_t(void*, void*)>;
		using TreeAnimClear = Hook<SWF_HOOK_TREE_ANIM_CLEAR, std::uint64_t(void*, std::uint64_t, std::uint64_t, std::uint64_t)>;

		using EffectFloatControllerUpdate = Hook<SWF_HOOK_EFFECT_FLOAT_CONTROLLER_UPDATE, void(void*, void*)>;
		using EffectColorControllerUpdate = Hook<SWF_HOOK_EFFECT_COLOR_CONTROLLER_UPDATE, void(void*, void*)>;
		using EffectMaterialCopyMembers = Hook<SWF_HOOK_EFFECT_MATERIAL_COPY_MEMBERS, void(void*, void*)>;
		using EffectSetMaterialAlpha = Hook<SWF_HOOK_EFFECT_SET_MATERIAL_ALPHA, void(void*, float)>;
		using EffectGetRenderPasses = Hook<SWF_HOOK_EFFECT_GET_RENDER_PASSES, void*(void*, void*, std::uint32_t, void*)>;
		using EffectDataSet = Hook<SWF_HOOK_EFFECT_DATA_SET, void(void*, void*)>;

		/// The load task's store of Load3D's result: the event fires before the task holds the object.
		struct Loaded3DStore
		{
			static inline void* (*original)(void*, void*) = nullptr;

			static void* Thunk(void* slot, void* object)
			{
				if (object) {
					SWF_Loaded3DEvent event{};
					event.header.size = sizeof(event);
					event.header.id = SWF_EVENT_3D_LOADED;
					event.object = object;
					dispatch::Fire(event.header);
				}
				return original(slot, object);
			}

			static void* ThunkAddress() { return reinterpret_cast<void*>(&Thunk); }
		};

		/// NiSwitchNode::OnVisible: a stale selected child's write made by SWF, between its events, before the engine's cull of the
		/// child, which then finds the child current. Without a subscriber the engine makes the write itself.
		struct SwitchOnVisible
		{
			static inline void (*original)(void*, void*, std::int32_t) = nullptr;

			static void Thunk(void* node, void* culler, std::int32_t group)
			{
				switches::StaleChild stale;
				if (switches::Stale(node, stale) && switches::Followed())
					switches::Update(node, stale);
				original(node, culler, group);
			}

			static void** OriginalSlot() { return reinterpret_cast<void**>(&original); }
			static void* ThunkAddress() { return reinterpret_cast<void*>(&Thunk); }
		};

		/// What a family hooks: detours at function starts, vtable slots swapped, and call sites.
		struct Plan
		{
			std::vector<hooking::Detour> detours;
			std::vector<hooking::SlotSwap> swaps;
			std::vector<hooking::SitePatch> sites;
			std::vector<std::uintptr_t> siteTargets;  // what each site calls now (0: not the engine's call, nor a hook chaining to it)
			std::vector<std::uintptr_t> targets;      // every engine function a detour starts at, or a site calls
			std::vector<hooking::Vtable> vtables;
		};

		template <class H>
		void DetourAt(Plan& plan, std::uintptr_t target)
		{
			H::original = reinterpret_cast<decltype(H::original)>(target);
			plan.detours.push_back({ H::OriginalSlot(), H::ThunkAddress() });
			plan.targets.push_back(target);
		}

		template <class H>
		void SwapSlot(Plan& plan, const hooking::Image& image, const hooking::Vtable& vtable, std::size_t slot)
		{
			plan.swaps.push_back({ hooking::SlotAddress(image, vtable, slot), H::OriginalSlot(), H::ThunkAddress() });
			plan.vtables.push_back(vtable);
		}

		const char* NameOf(SWF_Caps family);

		// One call site of `engine`, rewritten to call S's thunk, which calls on to what the site called.
		template <class S>
		void PatchSite(Plan& plan, const hooking::Image& image, SWF_Caps family, std::uint32_t site, std::uintptr_t engine)
		{
			const std::uintptr_t current = hooking::ChainedCallTarget(image, site, engine, NameOf(family));
			S::original = reinterpret_cast<decltype(S::original)>(current);
			plan.sites.push_back({ site, 5, S::ThunkAddress() });
			plan.siteTargets.push_back(current);
		}

		// Every call site of the hook's function, rewritten to call a thunk of its own (H<site>), which calls on to what the site
		// called: the engine function, or another plugin's hook there that calls on to it (as write_call<5> keeps the call it took).
		template <template <std::uint32_t> class H, std::uint32_t... V>
		void PatchAt(Plan& plan, const hooking::Image& image, const HookTargets& targets, SWF_Caps family, std::uint32_t hook,
			std::integer_sequence<std::uint32_t, V...>)
		{
			static_assert(sizeof...(V) == std::tuple_size_v<decltype(CallSites::offsets)>);
			const std::uintptr_t engine = hooking::At(image, targets.functions[hook]);
			const CallSites& sites = targets.callSites[hook];
			auto patch = [&]<class S>(std::uint32_t i) {
				if (i >= sites.count)
					return;
				PatchSite<S>(plan, image, family, sites.offsets[i], engine);
			};
			(patch.template operator()<H<V>>(V), ...);
			plan.targets.push_back(engine);
		}

		template <template <std::uint32_t> class H>
		void PatchAt(Plan& plan, const hooking::Image& image, const HookTargets& targets, SWF_Caps family, std::uint32_t hook)
		{
			PatchAt<H>(plan, image, targets, family, hook, std::make_integer_sequence<std::uint32_t, 8>{});
		}

		template <std::uint32_t... V>
		void DetourDecals(Plan& plan, const hooking::Image& image, const HookTargets& targets, std::integer_sequence<std::uint32_t, V...>)
		{
			(DetourAt<DecalArrayEdit<V>>(plan, hooking::At(image, targets.decalArrayEdits[V])), ...);
		}

		template <std::uint32_t... V>
		void SwapMaterials(Plan& plan, const hooking::Image& image, const HookTargets& targets, std::integer_sequence<std::uint32_t, V...>)
		{
			((SwapSlot<MaterialCopyMembers<V>>(plan, image, targets.lightingMaterials[V], 0x02),
				 SwapSlot<MaterialLoadTextureSet<V>>(plan, image, targets.lightingMaterials[V], 0x08),
				 SwapSlot<MaterialClearTextures<V>>(plan, image, targets.lightingMaterials[V], 0x09),
				 SwapSlot<MaterialReceiveValues<V>>(plan, image, targets.lightingMaterials[V], 0x0A)),
				...);
		}

		// Builds the plan without touching memory beyond reading vtable slots and call sites, which only happens once every vtable
		// it reads has matched its RTTI (the verify pass).
		bool Build(SWF_Caps family, const hooking::Image& image, const HookTargets& targets, Plan& plan, bool readSlots)
		{
			switch (family) {
			case SWF_CAP_FADE_CALLS:
				plan.vtables.push_back(targets.fadeNode);
				if (readSlots)
					DetourAt<FadeOnVisible>(plan, hooking::SlotImplementation(image, targets.fadeNode, 0x34, targets.fadeOnVisible, "fade calls"));
				DetourAt<FadeUpdate>(plan, hooking::At(image, targets.functions[SWF_HOOK_FADE_UPDATE]));
				DetourAt<FadeLodLevel>(plan, hooking::At(image, targets.functions[SWF_HOOK_FADE_LOD_LEVEL]));
				DetourAt<FadeSetRange>(plan, hooking::At(image, targets.functions[SWF_HOOK_FADE_SET_RANGE]));
				DetourAt<FadeSetLodType>(plan, hooking::At(image, targets.functions[SWF_HOOK_FADE_SET_LOD_TYPE]));
				DetourAt<FadeSnap>(plan, hooking::At(image, targets.functions[SWF_HOOK_FADE_SNAP]));
				return true;
			case SWF_CAP_NODE_CALLS:
				DetourAt<CellPlaceReference>(plan, hooking::At(image, targets.functions[SWF_HOOK_CELL_PLACE_REFERENCE]));
				DetourAt<CellPlaceReferenceAt>(plan, hooking::At(image, targets.functions[SWF_HOOK_CELL_PLACE_REFERENCE_AT]));
				DetourAt<RigidBodyMotionType>(plan, hooking::At(image, targets.functions[SWF_HOOK_RIGID_BODY_MOTION_TYPE]));
				DetourAt<ReleaseCollisionObject>(plan, hooking::At(image, targets.functions[SWF_HOOK_RELEASE_COLLISION_OBJECT]));
				DetourAt<SetCollisionObject>(plan, hooking::At(image, targets.functions[SWF_HOOK_SET_COLLISION_OBJECT]));
				DetourAt<PrependController>(plan, hooking::At(image, targets.functions[SWF_HOOK_PREPEND_CONTROLLER]));
				DetourAt<RemoveController>(plan, hooking::At(image, targets.functions[SWF_HOOK_REMOVE_CONTROLLER]));
				DetourAt<HavokNodeTransform>(plan, hooking::At(image, targets.functions[SWF_HOOK_HAVOK_NODE_TRANSFORM]));
				DetourAt<DismemberPartition>(plan, hooking::At(image, targets.functions[SWF_HOOK_DISMEMBER_PARTITION]));
				DetourAt<BipedDismemberPartitions>(plan, hooking::At(image, targets.functions[SWF_HOOK_BIPED_DISMEMBER_PARTITIONS]));
				DetourAt<DismemberShowAll>(plan, hooking::At(image, targets.functions[SWF_HOOK_DISMEMBER_SHOW_ALL]));
				DetourAt<HavokInit>(plan, hooking::At(image, targets.functions[SWF_HOOK_HAVOK_INIT]));
				DetourAt<ReferenceDisable>(plan, hooking::At(image, targets.functions[SWF_HOOK_REFERENCE_DISABLE]));
				DetourAt<EnableCommand>(plan, hooking::At(image, targets.functions[SWF_HOOK_ENABLE_COMMAND]));
				DetourAt<DisableCommand>(plan, hooking::At(image, targets.functions[SWF_HOOK_DISABLE_COMMAND]));
				DetourAt<ReferenceEnable>(plan, hooking::At(image, targets.functions[SWF_HOOK_REFERENCE_ENABLE]));
				DetourAt<AnimatedCellObjects>(plan, hooking::At(image, targets.functions[SWF_HOOK_ANIMATED_CELL_OBJECTS]));
				DetourAt<ParticlesJob>(plan, hooking::At(image, targets.functions[SWF_HOOK_PARTICLES_JOB]));
				DetourAt<UpdateCellNode>(plan, hooking::At(image, targets.functions[SWF_HOOK_UPDATE_CELL_NODE]));
				DetourAt<AddLight>(plan, hooking::At(image, targets.functions[SWF_HOOK_ADD_LIGHT]));
				DetourAt<AddBSLight>(plan, hooking::At(image, targets.functions[SWF_HOOK_ADD_BSLIGHT]));
				DetourAt<RemoveLight>(plan, hooking::At(image, targets.functions[SWF_HOOK_REMOVE_LIGHT]));
				DetourAt<ObjectUpdate>(plan, hooking::At(image, targets.functions[SWF_HOOK_OBJECT_UPDATE]));
				DetourAt<ProcessQueuedLights>(plan, hooking::At(image, targets.functions[SWF_HOOK_PROCESS_QUEUED_LIGHTS]));
				DetourAt<CellLightColors>(plan, hooking::At(image, targets.functions[SWF_HOOK_CELL_LIGHT_COLORS]));
				return true;
			case SWF_CAP_PROPERTY_CALLS:
				DetourAt<PropertySetFlags>(plan, hooking::At(image, targets.functions[SWF_HOOK_PROPERTY_SET_FLAGS]));
				DetourAt<PropertySetMaterial>(plan, hooking::At(image, targets.functions[SWF_HOOK_PROPERTY_SET_MATERIAL]));
				DetourAt<PropertiesSetFlag>(plan, hooking::At(image, targets.functions[SWF_HOOK_PROPERTIES_SET_FLAG]));
				DetourAt<PropertiesSetFadeNode>(plan, hooking::At(image, targets.functions[SWF_HOOK_PROPERTIES_SET_FADE_NODE]));
				DetourAt<PropertiesProjectedUV>(plan, hooking::At(image, targets.functions[SWF_HOOK_PROPERTIES_PROJECTED_UV]));
				DetourAt<SetExternalEmittance>(plan, hooking::At(image, targets.functions[SWF_HOOK_SET_EXTERNAL_EMITTANCE]));
				DetourAt<SkySetColor>(plan, hooking::At(image, targets.functions[SWF_HOOK_SKY_SET_COLOR]));
				DetourAt<SetRefraction>(plan, hooking::At(image, targets.functions[SWF_HOOK_SET_REFRACTION]));
				DetourAt<WaterAdd>(plan, hooking::At(image, targets.functions[SWF_HOOK_WATER_ADD]));
				DetourAt<WaterFlowmap>(plan, hooking::At(image, targets.functions[SWF_HOOK_WATER_FLOWMAP]));
				SwapSlot<LightingSetMaterialAlpha>(plan, image, targets.lightingProperty, 0x31);
				SwapSlot<LightingGetRenderPasses>(plan, image, targets.lightingProperty, 0x2A);
				SwapSlot<LightingAcceptsEffectData>(plan, image, targets.lightingProperty, 0x39);
				return true;
			case SWF_CAP_GEOMETRY_CALLS:
				DetourAt<GeometryAttachAlpha>(plan, hooking::At(image, targets.functions[SWF_HOOK_GEOMETRY_ATTACH_ALPHA]));
				DetourAt<AlphasSetThreshold>(plan, hooking::At(image, targets.functions[SWF_HOOK_ALPHAS_SET_THRESHOLD]));
				DetourAt<FloraHarvestAlphas>(plan, hooking::At(image, targets.functions[SWF_HOOK_FLORA_HARVEST_ALPHAS]));
				DetourAt<WeaponBloodGeometry>(plan, hooking::At(image, targets.functions[SWF_HOOK_WEAPON_BLOOD_GEOMETRY]));
				DetourAt<LandSetupProperties>(plan, hooking::At(image, targets.functions[SWF_HOOK_LAND_SETUP_PROPERTIES]));
				DetourAt<LandBlendParams>(plan, hooking::At(image, targets.functions[SWF_HOOK_LAND_BLEND_PARAMS]));
				return true;
			case SWF_CAP_MATERIAL_CALLS:
				SwapSlot<FloatControllerUpdate>(plan, image, targets.floatController, 0x27);
				SwapSlot<ColorControllerUpdate>(plan, image, targets.colorController, 0x27);
				SwapMaterials(plan, image, targets, std::make_integer_sequence<std::uint32_t, 14>{});
				DetourAt<WaterNormalsUpdate>(plan, hooking::At(image, targets.functions[SWF_HOOK_WATER_NORMALS_UPDATE]));
				SwapSlot<AlphaTestRefControllerUpdate>(plan, image, targets.alphaTestRefController, 0x27);
				return true;
			case SWF_CAP_ACTOR_CALLS:
				SwapSlot<ActorSetAlpha<0>>(plan, image, targets.actors[0], 0xE1);
				SwapSlot<ActorSetAlpha<1>>(plan, image, targets.actors[1], 0xE1);
				SwapSlot<ActorSetAlpha<2>>(plan, image, targets.actors[2], 0xE1);
				DetourAt<ActorUpdate3DPosition>(plan, hooking::At(image, targets.functions[SWF_HOOK_ACTOR_UPDATE_3D_POSITION]));
				DetourAt<ActorSkyCellSkin>(plan, hooking::At(image, targets.functions[SWF_HOOK_ACTOR_SKY_CELL_SKIN]));
				DetourAt<ActorRagdollJob>(plan, hooking::At(image, targets.functions[SWF_HOOK_ACTOR_RAGDOLL_JOB]));
				return true;
			case SWF_CAP_DECAL_CALLS:
				DetourDecals(plan, image, targets, std::make_integer_sequence<std::uint32_t, 5>{});
				return true;
			case SWF_CAP_LOD_SEGMENT_CALLS:
				if (readSlots) {
					PatchAt<LodSegmentShow>(plan, image, targets, family, SWF_HOOK_LOD_SEGMENT_SHOW);
					PatchAt<LodSegmentHide>(plan, image, targets, family, SWF_HOOK_LOD_SEGMENT_HIDE);
					PatchAt<LodSegmentShowAll>(plan, image, targets, family, SWF_HOOK_LOD_SEGMENT_SHOW_ALL);
				}
				return true;
			case SWF_CAP_TREE_LOD_CALLS:
				if (readSlots)
					PatchAt<TreeLodRefill>(plan, image, targets, family, SWF_HOOK_TREE_LOD_REFILL);
				SwapSlot<InstanceAddGroup>(plan, image, targets.instanceShape, 0x3C);
				SwapSlot<InstanceRemoveGroup>(plan, image, targets.instanceShape, 0x3D);
				return true;
			case SWF_CAP_TREE_ANIM_CALLS:
				DetourAt<TreeAnimAdd>(plan, hooking::At(image, targets.functions[SWF_HOOK_TREE_ANIM_ADD]));
				DetourAt<TreeAnimRemove>(plan, hooking::At(image, targets.functions[SWF_HOOK_TREE_ANIM_REMOVE]));
				DetourAt<TreeAnimClear>(plan, hooking::At(image, targets.functions[SWF_HOOK_TREE_ANIM_CLEAR]));
				return true;
			case SWF_CAP_EFFECT_CALLS:
				SwapSlot<EffectFloatControllerUpdate>(plan, image, targets.effectFloatController, 0x27);
				SwapSlot<EffectColorControllerUpdate>(plan, image, targets.effectColorController, 0x27);
				SwapSlot<EffectMaterialCopyMembers>(plan, image, targets.effectMaterial, 0x02);
				SwapSlot<EffectSetMaterialAlpha>(plan, image, targets.effectProperty, 0x31);
				SwapSlot<EffectGetRenderPasses>(plan, image, targets.effectProperty, 0x2A);
				DetourAt<EffectDataSet>(plan, hooking::At(image, targets.functions[SWF_HOOK_EFFECT_DATA_SET]));
				return true;
			case SWF_CAP_CELL_PLACEMENT_CALLS:
				DetourAt<CellPlace3D>(plan, hooking::At(image, targets.functions[SWF_HOOK_CELL_PLACE_3D]));
				return true;
			case SWF_CAP_ALWAYS_RENDER:
				DetourAt<PortalGraphCommit>(plan, hooking::At(image, targets.functions[SWF_HOOK_PORTAL_GRAPH_COMMIT]));
				DetourAt<PortalGraphAdd>(plan, hooking::At(image, targets.functions[SWF_HOOK_PORTAL_GRAPH_ADD]));
				DetourAt<PortalGraphRemove>(plan, hooking::At(image, targets.functions[SWF_HOOK_PORTAL_GRAPH_REMOVE]));
				DetourAt<PortalGraphDestroy>(plan, hooking::At(image, targets.functions[SWF_HOOK_PORTAL_GRAPH_DESTROY]));
				return true;
			case SWF_CAP_SWITCH_CHILD_CALLS:
				plan.vtables.push_back(targets.niSwitchNode);
				if (readSlots)
					DetourAt<SwitchOnVisible>(plan, hooking::SlotImplementation(image, targets.niSwitchNode, 0x34, targets.switchOnVisible, "switch child calls"));
				// Not hooked: the store the write calls, which must be in the image.
				plan.targets.push_back(hooking::At(image, targets.switchSetRevision));
				return true;
			case SWF_CAP_LOADED_3D:
				if (readSlots) {
					const std::uintptr_t assign = hooking::At(image, targets.loaded3DAssign);
					PatchSite<Loaded3DStore>(plan, image, family, targets.loaded3DStore, assign);
					plan.targets.push_back(assign);
				}
				return true;
			default:
				return false;
			}
		}

		const char* NameOf(SWF_Caps family)
		{
			switch (family) {
			case SWF_CAP_FADE_CALLS:
				return "fade calls";
			case SWF_CAP_NODE_CALLS:
				return "node calls";
			case SWF_CAP_PROPERTY_CALLS:
				return "property calls";
			case SWF_CAP_GEOMETRY_CALLS:
				return "geometry calls";
			case SWF_CAP_MATERIAL_CALLS:
				return "material calls";
			case SWF_CAP_ACTOR_CALLS:
				return "actor calls";
			case SWF_CAP_DECAL_CALLS:
				return "decal calls";
			case SWF_CAP_LOD_SEGMENT_CALLS:
				return "LOD segment calls";
			case SWF_CAP_TREE_LOD_CALLS:
				return "tree LOD calls";
			case SWF_CAP_TREE_ANIM_CALLS:
				return "tree animation calls";
			case SWF_CAP_EFFECT_CALLS:
				return "effect calls";
			case SWF_CAP_CELL_PLACEMENT_CALLS:
				return "cell placement calls";
			case SWF_CAP_ALWAYS_RENDER:
				return "always-render";
			case SWF_CAP_LOADED_3D:
				return "loaded 3D";
			case SWF_CAP_SWITCH_CHILD_CALLS:
				return "switch child calls";
			default:
				return "calls";
			}
		}
	}

	bool VerifyCalls(SWF_Caps family, const hooking::Image& image, const HookTargets& targets)
	{
		Plan vtables;
		if (!Build(family, image, targets, vtables, false))
			return false;
		for (const hooking::Vtable& vtable : vtables.vtables)
			if (!hooking::VtableMatches(image, vtable))
				return false;
		// The vtables are the expected classes: their slots can be read for the detour targets.
		Plan plan;
		Build(family, image, targets, plan, true);
		for (const std::uintptr_t target : plan.targets) {
			if (!hooking::InImage(image, target)) {
				log::Warn("{}: a target at {:#x} is outside the image", NameOf(family), target);
				return false;
			}
		}
		// A call site that calls neither the engine function nor another plugin's hook (ChainedCallTarget logged it): the family is
		// left out.
		return std::ranges::find(plan.siteTargets, std::uintptr_t(0)) == plan.siteTargets.end();
	}

	bool InstallCalls(SWF_Caps family, const hooking::Image& image, const HookTargets& targets)
	{
		Plan plan;
		if (!Build(family, image, targets, plan, true))
			return false;
		for (const std::uintptr_t target : plan.targets)
			if (!hooking::InImage(image, target))
				return false;
		if (std::ranges::find(plan.siteTargets, std::uintptr_t(0)) != plan.siteTargets.end())
			return false;
		// The sites' stubs are placed first and written last: a family whose sites or detours fail installs nothing.
		std::optional<hooking::PendingCalls> sites;
		if (!plan.sites.empty()) {
			sites.emplace(hooking::PrepareCallSites(image, plan.sites));
			if (!*sites) {
				log::Warn("{}: no room for the call sites' stubs", NameOf(family));
				return false;
			}
		}
		if (!hooking::AttachAll(plan.detours, NameOf(family)))
			return false;
		if (sites)
			sites->Commit();
		hooking::SwapAll(plan.swaps);
		if (family == SWF_CAP_SWITCH_CHILD_CALLS)
			switches::Bind(hooking::At(image, targets.switchSetRevision));
		log::Info("{}: {} detours, {} vtable slots, {} call sites", NameOf(family), plan.detours.size(), plan.swaps.size(), plan.sites.size());
		return true;
	}

	SWF_Caps CallFamilyOf(std::uint32_t hook)
	{
		if (hook >= SWF_HOOK_FADE_ON_VISIBLE && hook <= SWF_HOOK_FADE_SET_LOD_TYPE)
			return SWF_CAP_FADE_CALLS;
		if ((hook >= SWF_HOOK_CELL_PLACE_REFERENCE && hook <= SWF_HOOK_BIPED_DISMEMBER_PARTITIONS) || (hook >= SWF_HOOK_HAVOK_INIT && hook <= SWF_HOOK_ENABLE_COMMAND) ||
			hook == SWF_HOOK_REFERENCE_ENABLE || hook == SWF_HOOK_DISABLE_COMMAND || hook == SWF_HOOK_ANIMATED_CELL_OBJECTS || hook == SWF_HOOK_PARTICLES_JOB || hook == SWF_HOOK_UPDATE_CELL_NODE ||
			hook == SWF_HOOK_DISMEMBER_SHOW_ALL ||
			(hook >= SWF_HOOK_ADD_LIGHT && hook <= SWF_HOOK_CELL_LIGHT_COLORS))
			return SWF_CAP_NODE_CALLS;
		if ((hook >= SWF_HOOK_PROPERTY_SET_FLAGS && hook <= SWF_HOOK_SKY_SET_COLOR) || hook == SWF_HOOK_SET_REFRACTION || hook == SWF_HOOK_WATER_ADD || hook == SWF_HOOK_WATER_FLOWMAP ||
			hook == SWF_HOOK_LIGHTING_ACCEPTS_EFFECT_DATA)
			return SWF_CAP_PROPERTY_CALLS;
		if ((hook >= SWF_HOOK_GEOMETRY_ATTACH_ALPHA && hook <= SWF_HOOK_LAND_BLEND_PARAMS) || hook == SWF_HOOK_FLORA_HARVEST_ALPHAS)
			return SWF_CAP_GEOMETRY_CALLS;
		if ((hook >= SWF_HOOK_FLOAT_CONTROLLER_UPDATE && hook <= SWF_HOOK_MATERIAL_RECEIVE_VALUES) || hook == SWF_HOOK_WATER_NORMALS_UPDATE ||
			hook == SWF_HOOK_ALPHA_TEST_REF_CONTROLLER_UPDATE)
			return SWF_CAP_MATERIAL_CALLS;
		if (hook == SWF_HOOK_FADE_SNAP)
			return SWF_CAP_FADE_CALLS;
		if (hook >= SWF_HOOK_ACTOR_SET_ALPHA && hook <= SWF_HOOK_ACTOR_RAGDOLL_JOB)
			return SWF_CAP_ACTOR_CALLS;
		if (hook == SWF_HOOK_DECAL_ARRAY_EDIT)
			return SWF_CAP_DECAL_CALLS;
		if (hook >= SWF_HOOK_LOD_SEGMENT_SHOW && hook <= SWF_HOOK_LOD_SEGMENT_SHOW_ALL)
			return SWF_CAP_LOD_SEGMENT_CALLS;
		if (hook >= SWF_HOOK_TREE_LOD_REFILL && hook <= SWF_HOOK_INSTANCE_REMOVE_GROUP)
			return SWF_CAP_TREE_LOD_CALLS;
		if (hook >= SWF_HOOK_TREE_ANIM_ADD && hook <= SWF_HOOK_TREE_ANIM_CLEAR)
			return SWF_CAP_TREE_ANIM_CALLS;
		if ((hook >= SWF_HOOK_EFFECT_FLOAT_CONTROLLER_UPDATE && hook <= SWF_HOOK_EFFECT_MATERIAL_COPY_MEMBERS) || hook == SWF_HOOK_EFFECT_SET_MATERIAL_ALPHA ||
			hook == SWF_HOOK_EFFECT_DATA_SET || hook == SWF_HOOK_EFFECT_GET_RENDER_PASSES)
			return SWF_CAP_EFFECT_CALLS;
		if (hook == SWF_HOOK_CELL_PLACE_3D)
			return SWF_CAP_CELL_PLACEMENT_CALLS;
		if (hook >= SWF_HOOK_PORTAL_GRAPH_COMMIT && hook <= SWF_HOOK_PORTAL_GRAPH_DESTROY)
			return SWF_CAP_ALWAYS_RENDER;
		if (hook == SWF_HOOK_SWITCH_CHILD_UPDATE)
			return SWF_CAP_SWITCH_CHILD_CALLS;
		return 0;
	}
}
