/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Panthuncia. The MIT License: see LICENSE in this directory.
 *
 * SceneWriterFramework (SWF) public C ABI.
 *
 * Every copy of SWF in the process (the standalone SceneWriterFramework.dll, or a copy
 * embedded in another mod) is a candidate. At SKSE kPostLoad the copies elect one
 * provider, which hooks the engine's scene writers and serves this API to everyone.
 *
 * ABI rules (enforced by tests/abi_layout.cpp and the election tests):
 *  - Within an ABI major, structs and tables only grow at the end. EVERY INCOMPATIBLE CHANGE RAISES SWF_ABI_MAJOR, also before SWF 1.0.0.
 *  - Every change of the ABI also raises the implementation version (cmake/SWFVersion.cmake), which the election compares.
 *  - Every struct begins with a uint32_t size, set by whoever makes the struct; readers use only fields inside it.
 *  - Event, filter, hook, capability, field and result ids are append-only.
 *  - No C++ type, exception or allocation crosses the boundary.
 *  - Strings are UTF-8. Those handed out live as long as the process, except in the structs a callback gets (CheckIntegrity): these are
 *    valid during the callback only.
 *  - All majors share one election, since two providers would hook the engine twice. So a provider serves its own major and the older
 *    ones back to SWF_CandidateInfo::abiOldestMajor, all on the same hooks. From SWF 1.0.0 on that is every major since the one of
 *    1.0.0. The majors before it are pre-release: a later copy need not serve them.
 *  - A client whose major the provider does not serve, or whose minor is newer than the provider's, gets no table and never a wrong one:
 *    GetApi returns null, SWF_ConnectOrWhy says SWF_E_UNSUPPORTED, and the provider's log names both versions.
 *  - A DLL that subscribed or added a filter must stay loaded for the life of the process: a dispatch already running may still call it
 *    after Unsubscribe.
 *
 * This header and the others in this directory are SWF's interface headers. A plugin that uses SWF only
 * through them is not bound by the GPL that covers the rest of SWF (EXCEPTIONS.md, "Interface Exception").
 * Such a plugin connects to the provider with swf/swf_loader.h (C) or swf/swf.hpp (C++), and needs a
 * provider installed: the SceneWriterFramework plugin, or a mod that embeds it.
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SWF_ABI_MAJOR 2
#define SWF_ABI_MINOR 2

/* Frozen for every ABI major: the name of the export every candidate provides. */
#define SWF_CANDIDATE_EXPORT "SWF_Candidate"

/* Packed implementation version: major.minor.patch.build, 16 bits each. */
#define SWF_MAKE_VERSION(major, minor, patch, build) \
	((((uint64_t)(major)) << 48) | (((uint64_t)(minor)) << 32) | (((uint64_t)(patch)) << 16) | ((uint64_t)(build)))

typedef int32_t SWF_Result;
#define SWF_OK 0
#define SWF_E_NOT_READY 1   /* no provider */
#define SWF_E_INVALID 2     /* bad argument */
#define SWF_E_UNSUPPORTED 3 /* id, runtime or ABI this provider does not support */
#define SWF_E_FAILED 4      /* activation or install failed */
#define SWF_E_DISABLED 5    /* disabled by SceneWriterFramework.ini */
#define SWF_E_SUPERSEDED 6  /* another candidate is already the provider */
#define SWF_E_FULL 7        /* reserved: SWF has no subscriber limit */

/* Game runtimes a candidate has address tables for (bit per runtime). */
#define SWF_RUNTIME_AE_1_6_1170 (1ull << 0)
#define SWF_RUNTIME_SE_1_5_97 (1ull << 1)
#define SWF_RUNTIME_AE_1_7_104 (1ull << 2)
#define SWF_RUNTIME_AE_1_6_1179_GOG (1ull << 3)

/* Capability bits: one per hook family that installed successfully. */
typedef uint64_t SWF_Caps;
#define SWF_CAP_HIDDEN (1ull << 0)       /* SWF_EVENT_HIDDEN, SWF_FILTER_SHOW */
#define SWF_CAP_SWITCH_INDEX (1ull << 1) /* SWF_EVENT_SWITCH_INDEX */
#define SWF_CAP_FADE_RESET (1ull << 2)   /* SWF_EVENT_FADE_RESET */
#define SWF_CAP_STRUCTURE (1ull << 3)          /* SWF_EVENT_CHILD_ATTACHED, SWF_EVENT_CHILD_DETACHING, SWF_EVENT_CHILD_DETACHED, SWF_EVENT_CHILDREN_COMPACTED */
#define SWF_CAP_SWITCH_STRUCTURAL (1ull << 4)  /* SWF_EVENT_SWITCH_STRUCTURAL */
#define SWF_CAP_MOVES (1ull << 5)              /* SWF_EVENT_MOVED, SWF_EVENT_MULTIBOUND_MOVED */
#define SWF_CAP_FADE_CALLS (1ull << 6)         /* SWF_HOOK_FADE_* */
#define SWF_CAP_NODE_CALLS (1ull << 7)         /* SWF_HOOK_CELL_*, collision (and SWF_HOOK_HAVOK_INIT), controllers, dismember */
#define SWF_CAP_PROPERTY_CALLS (1ull << 8)     /* SWF_HOOK_PROPERTY_*, SWF_HOOK_LIGHTING_*, emittance */
#define SWF_CAP_GEOMETRY_CALLS (1ull << 9)     /* alpha, weapon blood, land */
#define SWF_CAP_MATERIAL_CALLS (1ull << 10)    /* controllers' and materials' in-place writes */
#define SWF_CAP_ACTOR_CALLS (1ull << 11)       /* SWF_HOOK_ACTOR_* */
#define SWF_CAP_DECAL_CALLS (1ull << 12)       /* SWF_HOOK_DECAL_ARRAY_EDIT */
#define SWF_CAP_LOD_SEGMENT_CALLS (1ull << 13) /* SWF_HOOK_LOD_SEGMENT_* */
#define SWF_CAP_TREE_LOD_CALLS (1ull << 14)    /* SWF_HOOK_TREE_LOD_REFILL, SWF_HOOK_INSTANCE_* */
#define SWF_CAP_TREE_ANIM_CALLS (1ull << 15)   /* SWF_HOOK_TREE_ANIM_*, SWF_FILTER_CALL(SWF_HOOK_TREE_ANIM_REMOVE) */
#define SWF_CAP_EFFECT_CALLS (1ull << 16)      /* SWF_HOOK_EFFECT_* */
#define SWF_CAP_CELL_PLACEMENT_CALLS (1ull << 17) /* SWF_HOOK_CELL_PLACE_3D. A family of its own so that another plugin's patch
                                                   * of the room placement fails only this bit, not the node calls */
#define SWF_CAP_ALWAYS_RENDER (1ull << 18)          /* SWF_EVENT_ALWAYS_RENDER, SWF_HOOK_PORTAL_GRAPH_* */
#define SWF_CAP_LOADED_3D (1ull << 19)              /* SWF_EVENT_3D_LOADED */
#define SWF_CAP_SWITCH_CHILD_CALLS (1ull << 20)     /* SWF_HOOK_SWITCH_CHILD_UPDATE, SWF_WRITE_SWITCH_CHILD_CURRENT */

/* Subscription phases. Function-hook events fire PRE and POST around the engine call;
 * store events fire POST only. A subscription may ask for both. */
#define SWF_PHASE_PRE (1u << 0)
#define SWF_PHASE_POST (1u << 1)

/* Event ids. */
#define SWF_EVENT_WRITTEN 1      /* SWF_WrittenEvent: a client reported a direct write */
#define SWF_EVENT_HIDDEN 2       /* SWF_HiddenEvent: an engine store changed NiAVObject::flags bit 0 */
#define SWF_EVENT_SWITCH_INDEX 3 /* SWF_SwitchIndexEvent: an engine store changed NiSwitchNode::index */
#define SWF_EVENT_FADE_RESET 4   /* SWF_FadeResetEvent: an engine store reset BSFadeNode::currentFade */
#define SWF_EVENT_CHILD_ATTACHED 5    /* SWF_ChildEvent, after an NiNode child edit attached `child` */
#define SWF_EVENT_CHILD_DETACHING 6   /* SWF_ChildEvent, before an NiNode child edit detaches `child` */
#define SWF_EVENT_SWITCH_STRUCTURAL 7 /* SWF_NodeEvent, after one of NiSwitchNode's own child edits */
#define SWF_EVENT_MOVED 8             /* SWF_MovedEvent, after an engine writer moved a reference or node */
#define SWF_EVENT_SCENE_WRITE 9       /* SWF_SceneWriteEvent, PRE and POST around a plugin's SWF_Api::Write */
#define SWF_EVENT_ALWAYS_RENDER 10    /* SWF_AlwaysRenderEvent, after an object entered or left a portal graph's always-render list */
#define SWF_EVENT_3D_LOADED 11        /* SWF_Loaded3DEvent, after a loader thread built a reference's 3D */
#define SWF_EVENT_CHILD_DETACHED 12   /* SWF_ChildEvent, after an NiNode child edit took `child` out of `parent`'s list */
#define SWF_EVENT_CHILDREN_COMPACTED 13 /* SWF_NodeEvent, after the engine closed the gaps in a node's child list */
#define SWF_EVENT_MULTIBOUND_MOVED 14 /* SWF_NodeEvent, after a multibound node's world bound became another one */

/* Filter ids. A filter runs before the write and may veto it. */
#define SWF_FILTER_SHOW 1 /* SWF_ShowFilterEvent: an engine LOD store about to clear kHidden */
/* SWF_CallEvent before a vetoable engine call (marked "vetoable" in the hook list), with its
 * arguments. A veto skips the call and both its events; the caller gets 0 back. */
#define SWF_FILTER_CALL_BASE 64
#define SWF_FILTER_CALL(hook) (SWF_FILTER_CALL_BASE + (hook))

/* Field bits shared by events that describe which fields of an object changed. */
typedef uint64_t SWF_Fields;
#define SWF_FIELD_HIDDEN (1ull << 0)
#define SWF_FIELD_TRANSFORM (1ull << 1)
#define SWF_FIELD_FADE (1ull << 2)
#define SWF_FIELD_SWITCH_INDEX (1ull << 3)
#define SWF_FIELD_CHILDREN (1ull << 4)
#define SWF_FIELD_PROPERTIES (1ull << 5)
#define SWF_FIELD_SHADER_FLAGS (1ull << 6)
#define SWF_FIELD_MATERIAL (1ull << 7)
#define SWF_FIELD_SKIN (1ull << 8)
#define SWF_FIELD_MESH (1ull << 9)

/* What NotifyWritten's object is for each field:
 *   SWF_FIELD_MATERIAL      a BSShaderProperty* (its material's values, textures or per-object values such as its emissive
 *                           colour or its effect data, written in place), a BSGeometry* (its shader property's), or the
 *                           BSShaderMaterial* itself
 *   SWF_FIELD_SHADER_FLAGS  a BSShaderProperty*, or a BSGeometry* (its shader property's)
 *   SWF_FIELD_PROPERTIES    a BSGeometry* whose shader or alpha property was replaced (prefer Write(SWF_WRITE_*_PROPERTY)),
 *                           or whose alpha property's threshold was stored in place (report every geometry sharing it)
 *   SWF_FIELD_SKIN          a BSGeometry* whose skin instance or skin partition was replaced, or whose partition's vertices
 *                           were rewritten (body morphs); report every geometry sharing the skin
 *   SWF_FIELD_MESH          a BSGeometry* whose own mesh was replaced: its rendererData (BSGraphics::TriShape), that
 *                           TriShape's vertex or index buffer, or its vertex description or counts. Report after the last
 *                           of these stores and before releasing the old TriShape or buffers: a subscriber may know the
 *                           mesh by its address, which a new shape can take as soon as it is freed. A skinned geometry's
 *                           partitions are SWF_FIELD_SKIN
 *   SWF_FIELD_TRANSFORM     an NiAVObject* moved outside the engine's update
 * The hidden bit and property swaps should go through Write instead, which stores them for you.
 * Every provider passes on bits it does not know, so a plugin needs no newer provider to report a newer field. */

typedef struct SWF_EventHeader
{
	uint32_t size;
	uint32_t id;
	uint32_t phase;    /* SWF_PHASE_PRE or SWF_PHASE_POST */
	uint32_t threadId; /* writer thread */
	uint64_t sequence; /* increasing per writer thread; PRE and POST of one call share it */
} SWF_EventHeader;

typedef struct SWF_WrittenEvent
{
	SWF_EventHeader header;
	void* object; /* engine object written (NiAVObject*, BSShaderProperty*, material...) */
	SWF_Fields fields;
} SWF_WrittenEvent;

/* Scene writes (SWF_Api::Write): fields a participating plugin writes through SWF instead of
 * storing them itself. SWF makes the store on the calling thread between SWF_EVENT_SCENE_WRITE's PRE and POST,
 * so every subscriber sees the plugin's write as it sees the engine's own writers'. A property is reference
 * counted as the engine's NiPointer counts it: the new one gains a reference before the store, and the old one
 * loses the field's after POST, so subscribers may read either during both phases. A write that changes
 * nothing stores nothing and fires nothing. */
#define SWF_WRITE_HIDDEN 1          /* NiAVObject*: flags bit 0 (kHidden); value 0 or 1 */
#define SWF_WRITE_SHADER_PROPERTY 2 /* BSGeometry*: its shader property; value a BSShaderProperty* (0 clears) */
#define SWF_WRITE_ALPHA_PROPERTY 3  /* BSGeometry*: its alpha property; value an NiAlphaProperty* (0 clears) */
#define SWF_WRITE_ALPHA_FLAGS 4     /* NiAlphaProperty*: its flags (blend, test and their modes); value the 16 bits */
#define SWF_WRITE_SWITCH_CHILD_CURRENT 5 /* NiSwitchNode*: its selected child brought up to date, as NiSwitchNode::OnVisible
                                          * does before it culls the child (SWF_HOOK_SWITCH_CHILD_UPDATE); value 0. For a
                                          * plugin that culls without the engine's cull. `before` is the child's revision,
                                          * `after` the switch's. Between SWF_EVENT_SCENE_WRITE's PRE and POST it fires
                                          * SWF_HOOK_SWITCH_CHILD_UPDATE's PRE and POST as the engine's call does, so a
                                          * subscriber to that hook sees both writers alike. SWF_E_UNSUPPORTED without
                                          * SWF_CAP_SWITCH_CHILD_CALLS */

typedef struct SWF_SceneWriteEvent
{
	SWF_EventHeader header;
	uint32_t kind; /* SWF_WRITE_* */
	uint32_t reserved;
	void* object;
	uint64_t before; /* the field's value before the store: a pointer, or the bit */
	uint64_t after;  /* the value written */
} SWF_SceneWriteEvent;

/* Engine stores. `site` indexes the provider's table for that event (stable within one
 * implVersion; SiteCount gives the count); `siteOffset` is the store's offset from the
 * game executable's image base. */
typedef struct SWF_HiddenEvent
{
	SWF_EventHeader header;
	void* object; /* NiAVObject*, after the store */
	uint32_t site;
	uint32_t siteOffset;
	uint32_t hidden; /* bit 0's value after the store */
	uint32_t reserved;
} SWF_HiddenEvent;

typedef struct SWF_SwitchIndexEvent
{
	SWF_EventHeader header;
	void* node; /* NiSwitchNode*, after the store */
	int32_t before;
	int32_t after;
	uint32_t site;
	uint32_t siteOffset;
} SWF_SwitchIndexEvent;

typedef struct SWF_FadeResetEvent
{
	SWF_EventHeader header;
	void* node; /* BSFadeNode*, after the store */
	float value; /* currentFade stored: 0 or 1 */
	uint32_t site;
	uint32_t siteOffset;
	uint32_t reserved;
} SWF_FadeResetEvent;

typedef struct SWF_ShowFilterEvent
{
	SWF_EventHeader header; /* header.id is SWF_FILTER_SHOW */
	void* object; /* NiAVObject* about to be shown; a veto leaves it hidden, with no event */
	uint32_t site;
	uint32_t siteOffset;
} SWF_ShowFilterEvent;

typedef struct SWF_ChildEvent
{
	SWF_EventHeader header;
	void* parent; /* NiNode* */
	void* child;  /* NiAVObject*; may be null (an empty slot set or detached) */
	uint32_t unchanged; /* CHILD_ATTACHED from SetAt: the slot already held `child` */
	uint32_t flags;     /* SWF_CHILD_* */
} SWF_ChildEvent;

/* SWF_EVENT_CHILD_DETACHED fires only for a child that was in the list before the engine's edit and is not in its slot after it, so
 * never for a null child, and never for what a class keeps outside NiNode's list (BSParticleSystemManager's world-space systems).
 * An override that calls NiNode's edit reports it twice, as with CHILD_DETACHING.
 * SWF holds a reference on `child` from before the engine's edit until the event's last callback returned, so its address isn't
 * another object's until then. If that reference is the last one, SWF destroys the child right after, on this thread, where the
 * engine's own detach would have. A subscriber that doesn't want that takes a reference of its own in the callback. */

/* SWF_ChildEvent::flags. A CHILD_DETACHING or CHILD_DETACHED that is the first half of a move: an attach or set is taking `child` from
 * its parent, and CHILD_ATTACHED for `child` follows on the same thread before that attach returns. */
#define SWF_CHILD_REPARENT 1u

typedef struct SWF_NodeEvent
{
	SWF_EventHeader header;
	void* node;
} SWF_NodeEvent;

/* SWF_EVENT_CHILDREN_COMPACTED fires only when a child is in another slot than before. The children, their order and their parent are the
 * same, and no child edit reports it. NiAVObject's own parent index isn't set yet: the list is what says the slots.
 * SWF_EVENT_MULTIBOUND_MOVED fires only for a write that changed the bound, in BSMultiBoundNode's UpdateWorldBound, which every update
 * pass of such a node runs. Some nodes get theirs from an update whose top is another object, after that object's own writes. */

/* Writers of SWF_EVENT_MOVED. */
#define SWF_MOVE_ANIMATION_GRAPH_PLACE 0  /* FUN_14066afa0: the animation graph placed a reference */
#define SWF_MOVE_REFERENCE_3D_POSITION 1  /* TESObjectREFR::Update3DPosition */
#define SWF_MOVE_GRAPH_ANIMATION 2        /* FUN_1402f75a0: a reference's graph animation */
#define SWF_MOVE_SELECTIVE_UPDATE 3       /* the cells' update passes: UpdateSelectedDownwardPass */
#define SWF_MOVE_PROJECTILE_3D 4          /* Projectile::Update3D (slot 0xAD): a projectile's world update, every frame */
#define SWF_MOVE_ANIMATION_START 5         /* TESObjectREFR::InitNonNPCAnimation (slot 0x76): started or placed a model of the reference (2.1) */

/* What SWF_MovedEvent::key points to. */
#define SWF_MOVED_KEY_REFERENCE 0 /* TESObjectREFR* */
#define SWF_MOVED_KEY_NODE 1      /* NiAVObject*: a node the cells' update passes moved that has no reference */

typedef struct SWF_MovedEvent
{
	SWF_EventHeader header;
	const void* key;  /* SWF_MOVED_KEY_* says which */
	uint32_t writer;  /* SWF_MOVE_* */
	uint32_t keyKind; /* SWF_MOVED_KEY_* */
} SWF_MovedEvent;

/* SWF_EVENT_ALWAYS_RENDER. A portal graph's always-render list (BSPortalGraph +0x58, count +0x68) holds
 * objects with no parent that ShadowSceneNode::OnVisible culls after the rooms. A reference whose 3D touches two or more
 * portals when it is placed goes there: the placement queues it (graph +0x78) and takes it out of its room, and the
 * graph's commit moves the queue into the list. The event fires on the writer's thread, once per object whose membership
 * changed, after the writer, with phase POST. An object that left is held by SWF until the callback returns. A graph's
 * destructor fires `removed` for each object still listed before it runs. An edit nested in another (SE's commit calls
 * the add) is reported by the outer one. */
#define SWF_ALWAYS_RENDER_ADDED 0
#define SWF_ALWAYS_RENDER_REMOVED 1

typedef struct SWF_AlwaysRenderEvent
{
	SWF_EventHeader header;
	void* graph;     /* BSPortalGraph* */
	void* object;    /* NiAVObject* */
	uint32_t change; /* SWF_ALWAYS_RENDER_ADDED or SWF_ALWAYS_RENDER_REMOVED */
	uint32_t hook;   /* the writer: SWF_HOOK_PORTAL_GRAPH_* */
} SWF_AlwaysRenderEvent;

/* SWF_EVENT_3D_LOADED. A queued reference's load task (QueuedReference::RunLoad3D, which the actor, character
 * and tree tasks share) called TESObjectREFR::Load3D and is about to store the result in the task. The object is complete and
 * has no parent; the game attaches it later, usually on another thread, or drops it if the task is cancelled. Fires on the
 * loader thread, with phase POST. The caller's reference keeps the object alive through the callback; take one of your own to
 * keep it longer. Until the callback returns no other thread can reach the subtree's nodes, but the shader properties, alpha
 * properties, materials and geometry buffers that clones of one model share may be written by other threads. A load that
 * returned no 3D fires nothing. */
typedef struct SWF_Loaded3DEvent
{
	SWF_EventHeader header;
	void* object; /* NiAVObject*, never null */
} SWF_Loaded3DEvent;

/* Engine call hooks. SWF_EVENT_CALL(hook) fires PRE before and POST after the engine function,
 * on the calling thread. `args` holds its arguments in order: pointers and unsigned integers
 * zero-extended, signed integers sign-extended, bools as 0 or 1, floats as their IEEE bits in
 * the low 32 bits. At POST `result` holds the return value the same way (0 for void). The
 * signatures below are the engine's (AE offsets from the image base; "slot" is a vtable slot
 * whose implementation SWF hooks). */
#define SWF_EVENT_CALL_BASE 64
#define SWF_EVENT_CALL(hook) (SWF_EVENT_CALL_BASE + (hook))
#define SWF_CALL_MAX_ARGS 8

typedef struct SWF_CallEvent
{
	SWF_EventHeader header;
	uint32_t hook;
	uint32_t argCount;
	uint64_t result;
	uint64_t args[SWF_CALL_MAX_ARGS]; /* last, so that a later minor can add arguments */
} SWF_CallEvent;

/* SWF_CAP_FADE_CALLS */
#define SWF_HOOK_FADE_ON_VISIBLE 1    /* BSFadeNode slot 0x34 (fade, NiCullingProcess*, int32 alphaGroup) */
#define SWF_HOOK_FADE_UPDATE 2        /* 0x147a160 (fade, float fadeAmount, camera) -> uint64 */
#define SWF_HOOK_FADE_LOD_LEVEL 3     /* 0x147a430 (fade, float level): the LOD level (+0x152 & 0xF) */
#define SWF_HOOK_FADE_SET_RANGE 4     /* 0x147a9b0 (fade, float near, float far) */
#define SWF_HOOK_FADE_SET_LOD_TYPE 5  /* 0x147aa00 (fade, uint8 type) */
/* SWF_CAP_NODE_CALLS */
#define SWF_HOOK_CELL_PLACE_REFERENCE 6       /* 0x2d1280 (TESObjectCELL*, TESObjectREFR*) */
#define SWF_HOOK_CELL_PLACE_REFERENCE_AT 7    /* 0x2d5090 (TESObjectCELL*, TESObjectREFR*, bool snap) -> void* */
#define SWF_HOOK_RIGID_BODY_MOTION_TYPE 8     /* 0xb44490 (hkpRigidBody*, uint32 type, uint32, uint32) */
#define SWF_HOOK_RELEASE_COLLISION_OBJECT 9   /* 0xe880e0 (visit*): the node is at visit +0x10 */
#define SWF_HOOK_SET_COLLISION_OBJECT 10      /* 0xe8bd40 (NiAVObject*, NiCollisionObject*) */
#define SWF_HOOK_PREPEND_CONTROLLER 11        /* 0xd268d0 (NiObjectNET*, NiTimeController*) */
#define SWF_HOOK_REMOVE_CONTROLLER 12         /* 0xd269a0 (NiObjectNET*, NiTimeController*) */
#define SWF_HOOK_HAVOK_NODE_TRANSFORM 13      /* 0xea55a0 (NiCollisionObject*, const transform*) */
#define SWF_HOOK_DISMEMBER_PARTITION 14       /* 0x21a530 (BSDismemberSkinInstance*, uint16 slot, bool visible) */
#define SWF_HOOK_BIPED_DISMEMBER_PARTITIONS 15 /* 0x218200 (biped, object, BSDismemberSkinInstance*, int32 slot, bool) */
/* SWF_CAP_PROPERTY_CALLS */
#define SWF_HOOK_PROPERTY_SET_FLAGS 16        /* 0x147bee0 BSShaderProperty::SetFlags (property, uint8 flag, bool set) */
#define SWF_HOOK_PROPERTY_SET_MATERIAL 17     /* 0x147bff0 BSShaderProperty::SetMaterial (property, material, bool unique) */
#define SWF_HOOK_LIGHTING_SET_MATERIAL_ALPHA 18 /* BSLightingShaderProperty slot 0x31 (property, float alpha) */
#define SWF_HOOK_LIGHTING_GET_RENDER_PASSES 19  /* BSLightingShaderProperty slot 0x2A (property, geometry, uint32 flags, accumulator) -> passes */
#define SWF_HOOK_PROPERTIES_SET_FLAG 20       /* 0x147c1e0 (object, uint32 flag, bool set, bool lightingOnly) -> uint64 */
#define SWF_HOOK_PROPERTIES_SET_FADE_NODE 21  /* 0x147c690 (BSFadeNode**, object) */
#define SWF_HOOK_PROPERTIES_PROJECTED_UV 22   /* 0x14abd10 (object, visitor) -> uint64 */
#define SWF_HOOK_SET_EXTERNAL_EMITTANCE 23    /* 0x1480fc0 (object, NiColor**) -> uint64 */
#define SWF_HOOK_SKY_SET_COLOR 24             /* 0x40d970 Sky::SetColor (sky, NiColor*, blend, float flash) */
/* SWF_CAP_GEOMETRY_CALLS */
#define SWF_HOOK_GEOMETRY_ATTACH_ALPHA 25     /* 0x267cf0 BSGeometry::AttachProperty (geometry, NiAlphaProperty*) */
#define SWF_HOOK_ALPHAS_SET_THRESHOLD 26      /* 0x14ab770 (object, visitor) -> uint64 */
#define SWF_HOOK_WEAPON_BLOOD_GEOMETRY 27     /* 0x14ab580 (object, visitor) -> uint64 */
#define SWF_HOOK_LAND_SETUP_PROPERTIES 28     /* 0x2ad800 (TESObjectLAND*) -> uint64 */
#define SWF_HOOK_LAND_BLEND_PARAMS 29         /* 0x2ad0e0 (TESObjectLAND*) */
/* SWF_CAP_MATERIAL_CALLS */
#define SWF_HOOK_FLOAT_CONTROLLER_UPDATE 30   /* BSLightingShaderPropertyFloatController slot 0x27 (controller, data) */
#define SWF_HOOK_COLOR_CONTROLLER_UPDATE 31   /* BSLightingShaderPropertyColorController slot 0x27 (controller, data) */
#define SWF_HOOK_MATERIAL_COPY_MEMBERS 32     /* the 14 Lighting material classes, slot 0x02 (material, source) */
#define SWF_HOOK_MATERIAL_LOAD_TEXTURE_SET 33 /* slot 0x08 (material, uint64, BSTextureSet*) */
#define SWF_HOOK_MATERIAL_CLEAR_TEXTURES 34   /* slot 0x09 (material) */
#define SWF_HOOK_MATERIAL_RECEIVE_VALUES 35   /* slot 0x0A (material, bool, bool, bool, bool, bool) */
/* SWF_CAP_FADE_CALLS */
#define SWF_HOOK_FADE_SNAP 36                 /* 0x147aa20 (node, camera) -> uint64: a fade node's placement snap */
/* SWF_CAP_ACTOR_CALLS */
#define SWF_HOOK_ACTOR_SET_ALPHA 37           /* Actor, Character, PlayerCharacter slot 0xE1 (actor, float alpha) */
#define SWF_HOOK_ACTOR_UPDATE_3D_POSITION 38  /* 0x69eb80 Actor::UpdateActor3DPosition (actor) */
#define SWF_HOOK_ACTOR_SKY_CELL_SKIN 39       /* 0x663430 (actor) -> uint64 */
#define SWF_HOOK_ACTOR_RAGDOLL_JOB 40         /* 0x770dc0 (list): actor handles at list +0x30, their count at +0x40 */
/* SWF_CAP_DECAL_CALLS */
#define SWF_HOOK_DECAL_ARRAY_EDIT 41          /* a BGSDecalNode's decal array edits (node, ...): 0x1fdfb0 append, 0x1fdc80 and
                                               * 0x1fdd50, 0x1fde40 erase, 0x1fdcb0 the geometry decal's update; args 1-3 are the
                                               * argument registers as passed, meaningful only per function */
/* SWF_CAP_LOD_SEGMENT_CALLS: every call of the three, at its call sites */
#define SWF_HOOK_LOD_SEGMENT_SHOW 42          /* 0xe31130 (BSSubIndexTriShape*, uint64 segment) */
#define SWF_HOOK_LOD_SEGMENT_HIDE 43          /* 0xe31160 (BSSubIndexTriShape*, uint64 segment) */
#define SWF_HOOK_LOD_SEGMENT_SHOW_ALL 44      /* 0xe310b0 (BSSubIndexTriShape*) */
/* SWF_CAP_TREE_LOD_CALLS */
#define SWF_HOOK_TREE_LOD_REFILL 45           /* 0x504a40 at its two call sites (BGSDistantTreeBlock*, TreeGroup*) */
#define SWF_HOOK_INSTANCE_ADD_GROUP 46        /* BSMultiStreamInstanceTriShape slot 0x3C (shape, uint32 count, const uint16* data,
                                               * uint32 shorts, float radius) -> uint32 index */
#define SWF_HOOK_INSTANCE_REMOVE_GROUP 47     /* slot 0x3D (shape, uint32 index) */
/* SWF_CAP_TREE_ANIM_CALLS: the tree manager's animation list */
#define SWF_HOOK_TREE_ANIM_ADD 48             /* 0x4376f0 (manager, BSLeafAnimNode*, uint64, uint64) */
#define SWF_HOOK_TREE_ANIM_REMOVE 49          /* 0x437840 (manager, node) -> uint64; vetoable */
#define SWF_HOOK_TREE_ANIM_CLEAR 50           /* 0x437ae0 (manager, uint64, uint64, uint64) -> uint64 */
/* SWF_CAP_EFFECT_CALLS */
#define SWF_HOOK_EFFECT_FLOAT_CONTROLLER_UPDATE 51 /* BSEffectShaderPropertyFloatController slot 0x27 (controller, data) */
#define SWF_HOOK_EFFECT_COLOR_CONTROLLER_UPDATE 52 /* BSEffectShaderPropertyColorController slot 0x27 (controller, data) */
#define SWF_HOOK_EFFECT_MATERIAL_COPY_MEMBERS 53   /* BSEffectShaderMaterial slot 0x02 (material, source) */
/* SWF_CAP_NODE_CALLS */
#define SWF_HOOK_HAVOK_INIT 54                /* 0xe86ad0 bhkWorld::InitHavok (world, NiAVObject* from, NiAVObject* to): moves a
                                               * collision object from `from` to `to` (SetCollisionObject on `to`, `from`'s
                                               * +0x40 cleared inline) */
#define SWF_HOOK_REFERENCE_DISABLE 55         /* 0xa3db90 (TESObjectREFR*, bool fadeOut, bool, handle*, uint32) -> bool: Papyrus
                                               * Disable's; with a fade, the 3D's LOD type set to 9 (+0x153) inline */
#define SWF_HOOK_ENABLE_COMMAND 56            /* 0x34c9f0, the script command Enable (8 arguments, the reference third) -> bool:
                                               * a LOD type of 9 reset to the model's, inline */
/* SWF_CAP_GEOMETRY_CALLS */
#define SWF_HOOK_FLORA_HARVEST_ALPHAS 57      /* 0x1e95a0 (object, const bool* harvested) -> uint64: the flora's harvested look,
                                               * recursive over the object's geometries: each alpha's threshold (+0x32) swapped
                                               * inline between the unharvested and harvested values. From the harvest and the
                                               * harvestable 3D's setup */
/* SWF_CAP_MATERIAL_CALLS */
#define SWF_HOOK_WATER_NORMALS_UPDATE 58      /* 0x520fa0 (TESWaterNormals*): the water object's per-frame material update, from
                                               * TESWaterSystem::Update and AddWater. While the form's +0x23C flag is set it
                                               * stores the queued normal textures into its BSWaterShaderMaterial (object +0x28)
                                               * at +0x40-+0x58 as they finish loading, the default normal map until then; every
                                               * call writes the normal scroll at +0x100-+0x11C */
/* SWF_CAP_NODE_CALLS */
#define SWF_HOOK_REFERENCE_ENABLE 59          /* 0xa3dd90 (TESObjectREFR*, bool fadeIn, bool, handle*, uint32) -> bool: Papyrus
                                               * Enable's; a 3D LOD type of 9 (+0x153) that a faded Disable left is reset to the
                                               * model's inline, on the VM thread */
/* SWF_CAP_PROPERTY_CALLS */
#define SWF_HOOK_SET_REFRACTION 60            /* 0x14ad9c0 NiAVObject::SetRefraction (object, bool on, float power, bool). It
                                               * recurses, so each geometry of the subtree is its own call: kTempRefraction
                                               * through SetFlags, then on a Lighting property the refraction power stored into
                                               * its material (+0x84) inline */
/* SWF_CAP_MATERIAL_CALLS */
#define SWF_HOOK_ALPHA_TEST_REF_CONTROLLER_UPDATE 61 /* BSNiAlphaPropertyTestRefController slot 0x27 (controller, data): the
                                                      * target NiAlphaProperty's threshold (+0x32) stored inline */
/* SWF_CAP_EFFECT_CALLS */
#define SWF_HOOK_EFFECT_SET_MATERIAL_ALPHA 62 /* BSEffectShaderProperty slot 0x31 (property, float alpha): material +0x54. From
                                               * decal fades and BSShaderUtil::SetMaterialAlpha */
#define SWF_HOOK_EFFECT_DATA_SET 63           /* 0x267da0 (BSShaderProperty*, BSEffectShaderData*): a shader property's effect
                                               * data (+0x68), from an effect shader's attach and detach walks. The property's
                                               * render passes are rebuilt (+0x34 = 0x7fffffff): a Lighting property gains or
                                               * loses its membrane pass */
/* SWF_CAP_NODE_CALLS */
#define SWF_HOOK_ANIMATED_CELL_OBJECTS 64     /* 0x6d3770 (job data): the "Animated cell object update" job of the main update's
                                               * lists. Havok's node transforms (SWF_HOOK_HAVOK_NODE_TRANSFORM) during the call
                                               * are those it drives; their children's world update runs inside it, so its POST
                                               * is the point where every node it moved is written */
#define SWF_HOOK_PARTICLES_JOB 65          /* 0x6d31a0 (): the "Particles" job of the main update's lists. It runs the particle
                                               * systems' updates (job list 10) and waits for them, so at its POST every system it
                                               * updated, and its world bound, is written */
#define SWF_HOOK_UPDATE_CELL_NODE 66       /* 0x659790 (NiAVObject*): one animated reference root's world update (flags
                                               * 0x2000), a job the Animated cell object update queues for each such root. It
                                               * writes the root's subtree transforms and bounds (particle effects' roots among
                                               * them), then releases the job's reference: the object may be gone at POST */
#define SWF_HOOK_ADD_LIGHT 67              /* 0x14a0940 ShadowSceneNode::AddLight (node, NiLight*, const LIGHT_CREATE_PARAMS*) ->
                                               * BSLight*: makes the light's BSLight and queues it for the node's active lists
                                               * (applied once a drawn frame). Any thread */
#define SWF_HOOK_ADD_BSLIGHT 68            /* 0x14a0c40 ShadowSceneNode::AddLight (node, BSLight*): queues an existing BSLight */
#define SWF_HOOK_REMOVE_LIGHT 69           /* 0x14a1250 ShadowSceneNode::RemoveLight (node, const NiPointer<BSLight>*): queues the
                                               * light's removal, unless the node's allowLightRemoveQueues (+0x300) is clear. Also
                                               * the path of RemoveLight (node, NiLight*) and ClearLightArrays */
#define SWF_HOOK_OBJECT_UPDATE 70          /* 0xd1bf70 NiAVObject::Update (object, NiUpdateData*): a subtree's world update
                                               * from its top (its downward pass, then the bounds up the parents). Every caller,
                                               * the task pool's 3D tasks and a flickering light's update among them */
#define SWF_HOOK_PROCESS_QUEUED_LIGHTS 71  /* 0x14a2170 ShadowSceneNode::ProcessAllQueuedLights (BSCullingProcess*): the four
                                               * scene graphs' light queues applied to their lists, then the lights' re-walk and
                                               * LOD fade (BSLight::CullAndFade). Once a drawn frame, on the thread drawing it */
#define SWF_HOOK_CELL_LIGHT_COLORS 72      /* 0x2b4390 (TESObjectCELL*, float): a loaded cell's weather-driven colours, from the
                                               * cell's managed-nodes job: the NiLight diffuse (+0x11C) of its references whose
                                               * light follows the region's weather, stored inline */
/* SWF_CAP_EFFECT_CALLS */
#define SWF_HOOK_EFFECT_GET_RENDER_PASSES 73 /* BSEffectShaderProperty slot 0x2A (property, geometry, uint32 flags, accumulator)
                                              * -> passes: the effect property's passes for a draw, on the thread that culls it.
                                              * The fade values it stores inline (the property's alpha) are written by its POST */
/* SWF_CAP_CELL_PLACEMENT_CALLS */
#define SWF_HOOK_CELL_PLACE_3D 74 /* 0x2c43f0 (TESObjectCELL*, TESObjectREFR*, bool recheck, bool skipLinked): a reference's
                                  * 3D placed in the cell's rooms. It walks the cell's room map (LOADED_CELL_DATA +0xB0) and
                                  * attaches the 3D under the room whose shape holds its world bound centre, as that bound is at
                                  * the call. From the 3D attach (SWF_HOOK_CELL_PLACE_REFERENCE's, at once or from the task queue),
                                  * TESObjectCELL::AttachReference, the managed-nodes update, actor moves and RaceSexMenu */
/* SWF_CAP_ALWAYS_RENDER: every write of a portal graph's always-render list (SWF_EVENT_ALWAYS_RENDER) */
#define SWF_HOOK_PORTAL_GRAPH_COMMIT 75  /* 0xe15490 (BSPortalGraph*): the queued adds (+0x78) into the list, the queued removals
                                          * (+0x90) out of it, under the graph lock. Main::Update's job and ShadowSceneNode's,
                                          * on ShadowSceneNode +0x228 */
#define SWF_HOOK_PORTAL_GRAPH_ADD 76     /* 0xe152b0 (BSPortalGraph*, NiAVObject*): an object added at once, if absent. The cell
                                          * attach's category nodes */
#define SWF_HOOK_PORTAL_GRAPH_REMOVE 77  /* 0xe153d0 (BSPortalGraph*, NiAVObject*): an object removed at once. The cell detach,
                                          * ShadowSceneNode's removal */
#define SWF_HOOK_PORTAL_GRAPH_DESTROY 78 /* 0xe147d0 ~BSPortalGraph (BSPortalGraph*): the list released with the graph */
/* SWF_CAP_PROPERTY_CALLS */
#define SWF_HOOK_WATER_ADD 79     /* 0x523280 TESWaterSystem::AddWater (system, NiAVObject* water, TESWaterForm*, float height,
                                   * multi-bounds, bool, bool): a water shape set up inline. Its BSWaterShaderProperty
                                   * (shape +0x128) takes the plane (+0xA0-+0xAC) and water flags (+0x88), and the form's
                                   * material through SetMaterial. A cell's water is attached to the scene before this
                                   * call, so the POST is where its property is complete */
#define SWF_HOOK_WATER_FLOWMAP 80 /* 0x5195d0 (system, TESObjectCELL*, BSGeometry* water): a cell water shape's flowmap
                                   * set up inline, from TESObjectCELL::BeginAttach after AddWater. Its
                                   * BSWaterShaderProperty takes the cell and flowmap offsets (+0x90-+0x9C) and the
                                   * flowmap and blend-normals water flags (+0x88, 0x8000 and 0x10000) */
/* SWF_CAP_NODE_CALLS */
#define SWF_HOOK_DISMEMBER_SHOW_ALL 81 /* 0xd31df0 (NiAVObject*, const char* except): every partition of each
                                        * BSDismemberSkinInstance under the object shown, inline, skipping objects named
                                        * except. A head attach does it on its loader thread, after the actor's 3D was loaded.
                                        * Recursive: one call per object, a geometry's own with the writes */
/* SWF_CAP_SWITCH_CHILD_CALLS */
#define SWF_HOOK_SWITCH_CHILD_UPDATE 82 /* NiSwitchNode::OnVisible's write (slot 0x34, 0xd29700) (NiSwitchNode*, NiAVObject*
                                         * child, uint32 index): the selected child's revision marked current
                                         * (childRevID[index] = revID, 0xd29990) and the child's UpdateDownwardPass (slot
                                         * 0x2C) with the switch's update time. Only when the child is not current: a
                                         * selection made since its last update. On the thread culling the switch, before its
                                         * cull of the child. Also fired by SWF_WRITE_SWITCH_CHILD_CURRENT */
/* SWF_CAP_PROPERTY_CALLS */
#define SWF_HOOK_LIGHTING_ACCEPTS_EFFECT_DATA 83 /* BSLightingShaderProperty slot 0x39 (property) -> bool: whether the property
                                                  * may take effect data. The engine's attach walk and CommonLib's
                                                  * NiAVObject::TintScenegraph ask it right before they store the data (+0x68).
                                                  * A plugin's store is inlined, and nothing else tells of it: the data is
                                                  * there once the asking thread has gone on */
/* SWF_CAP_NODE_CALLS */
#define SWF_HOOK_DISABLE_COMMAND 84           /* 0x34cb00, the script command Disable (8 arguments, the reference third) ->
                                               * bool: with a fade, the 3D's LOD type set to 9 (+0x153) inline */
#define SWF_HOOK_COUNT 85

/* Event callback. `scratch` points to SWF_SCRATCH_WORDS words private to this subscription
 * and this engine call, zeroed before the first dispatch. For a PRE|POST subscription they
 * survive from the PRE to the POST dispatch of the same call; otherwise they are fresh on
 * every dispatch. The pointer is valid until the callback returns. */
#define SWF_SCRATCH_WORDS 8
typedef void (*SWF_EventFn)(const SWF_EventHeader* event, uintptr_t* scratch, void* user);

/* Filter callback: return nonzero to veto the write. Filters run in priority order and
 * stop at the first veto. */
typedef int32_t (*SWF_FilterFn)(const SWF_EventHeader* event, void* user);

typedef uint64_t SWF_Subscription;

/* Kinds of patch the integrity check re-reads. */
#define SWF_SITE_DETOUR 1 /* the jump a detour wrote at a function's start */
#define SWF_SITE_CALL 2   /* a rewritten call site (a store, or a hooked call) */
#define SWF_SITE_SLOT 3   /* a swapped vtable slot */

/* One patch of SWF's that something rewrote after SWF installed it. */
typedef struct SWF_IntegrityEntry
{
	uint32_t size;
	uint32_t kind;     /* SWF_SITE_* */
	uintptr_t address; /* the patched bytes */
	uint32_t offset;   /* from the game executable's image base (0 outside it) */
	uint32_t reserved;
	const char* family; /* the hook family's name */
	const char* module; /* file name of the module the new bytes lead into, or null; valid during the callback */
	uintptr_t target;   /* the address the new bytes lead to (through relays outside any module) */
} SWF_IntegrityEntry;
typedef void (*SWF_IntegrityFn)(const SWF_IntegrityEntry* entry, void* user);

typedef struct SWF_ProviderInfo
{
	uint32_t size; /* the caller sets it to sizeof(SWF_ProviderInfo); GetProviderInfo to the bytes it filled */
	uint32_t abiMajor;
	uint32_t abiMinor;
	uint32_t candidateCount; /* candidates seen at election */
	uint64_t implVersion;
	uint64_t runtimeMask;
	SWF_Caps caps;
	const char* hostName; /* module file name of the DLL hosting the provider */
} SWF_ProviderInfo;

typedef struct SWF_Api
{
	uint32_t size;
	uint32_t abiMinor;

	/* Fills as much of `out` as both sides know (out->size). */
	SWF_Result (*GetProviderInfo)(SWF_ProviderInfo* out);
	SWF_Caps (*GetCaps)(void);

	/* Lower priority runs first; equal priorities run in subscription order. `out` is required, and gets the handle for Unsubscribe.
	 * The DLL holding `fn` must stay loaded for the life of the process, also after Unsubscribe. AddFilter: the same. */
	SWF_Result (*Subscribe)(uint32_t eventId, uint32_t phases, int32_t priority, SWF_EventFn fn, void* user, SWF_Subscription* out);
	SWF_Result (*Unsubscribe)(SWF_Subscription subscription);

	SWF_Result (*AddFilter)(uint32_t filterId, int32_t priority, SWF_FilterFn fn, void* user, SWF_Subscription* out);
	SWF_Result (*RemoveFilter)(SWF_Subscription filter);

	/* Report a direct write to scene state SWF could not observe. Fires SWF_EVENT_WRITTEN. */
	SWF_Result (*NotifyWritten)(void* object, SWF_Fields fields);

	/* Number of engine sites behind an event id (0 if not installed or not a store event). */
	uint32_t (*SiteCount)(uint32_t eventId);

	/* Maps an instruction address inside one of SWF's store stubs back to the engine store it
	 * replaced (for hardware-watch diagnostics). Any output pointer may be null. */
	SWF_Result (*ResolveSite)(uintptr_t address, uint32_t* eventId, uint32_t* site, uint32_t* siteOffset);

	/* Re-reads every patch SWF installed and reports each one rewritten since (by a plugin
	 * hooking the same code after SWF), with the module its new bytes lead into; also logs them. Repairs
	 * nothing: a later hook that calls on still reaches SWF's. `fn` may be null. Returns the count. Hosts
	 * call it once the game's data has loaded (SKSE kDataLoaded), when every plugin has installed. */
	uint32_t (*CheckIntegrity)(SWF_IntegrityFn fn, void* user);

	/* Writes `value` into `object`'s field `kind` (SWF_WRITE_*) and fires SWF_EVENT_SCENE_WRITE
	 * around the store. On any thread the engine allows that write on; SWF adds no locking of its own. */
	SWF_Result (*Write)(uint32_t kind, void* object, uint64_t value);
} SWF_Api;

/* Candidate states reported by SWF_CandidateInfo::GetState. */
#define SWF_STATE_IDLE 0
#define SWF_STATE_ACTIVE 1
#define SWF_STATE_FAILED 2

/* Frozen for every ABI major, so that copies of any two versions can hold one election. */
typedef struct SWF_CandidateInfo
{
	uint32_t size;
	uint32_t abiMajor;       /* this copy's */
	uint32_t abiOldestMajor; /* the oldest one it serves as the provider */
	uint32_t abiMinor;       /* of abiMajor */
	uint64_t implVersion;
	uint64_t runtimeMask; /* SWF_RUNTIME_*: the game versions it has tables for */
	const char* hostName;
	uint32_t (*GetState)(void);
	/* For the election only: installs on the first successful call, then returns the cached result. */
	SWF_Result (*Activate)(uint32_t candidateCount);
	/* The API of an ABI major, from abiOldestMajor to abiMajor, at `abiMinorWanted` or newer; null if this copy is not the provider, or does
	 * not serve that. The table belongs to that major only. */
	const void* (*GetApi)(uint32_t abiMajor, uint32_t abiMinorWanted);
} SWF_CandidateInfo;

typedef const SWF_CandidateInfo* (*SWF_CandidateFn)(void);

#ifdef __cplusplus
}
#endif
