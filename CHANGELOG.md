# Changelog

## 0.1.0 (unreleased)

First release. Supports SE 1.5.97, AE 1.6.1170, AE 1.7.104 and AE 1.6.1179 (GOG).

### Licensing and headers

- SWF is licensed under GPL-3.0-or-later with the Modding, Linking and Interface exceptions (EXCEPTIONS.md).
- MIT interface headers in `include/swf`, CMake target `swf::interface` (no dependencies):
  - `swf.h`, the C ABI;
  - `swf_loader.h`, a header-only C loader (`SWF_Connect`, `SWF_FindProvider`, `SWF_FormatVersion`);
  - `swf.hpp`, a header-only C++ layer with typed event structs, kept callables, write helpers and call argument casts.
- GPL headers in `include-gpl/swf`:
  - `swf_commonlib.h` (`swf::commonlib`), with events and writes typed as CommonLibSSE-NG's `RE::` classes;
  - `swf_embed.h` (`swf::embedded`).
- `swf_client.h` is gone. Clients use `swf_loader.h` or `swf.hpp`, and the election moved into the core.

### Provider and election

- Each copy of SWF, standalone or embedded, exports `SWF_Candidate_v1`.
- At `kPostLoad` the copies elect one provider: the newest copy that supports the running game version. The INI can pin a host or a version, or disable SWF.

### Hook families

| Kind | Families |
|---|---|
| Stores | hidden, switch-index, fade-reset |
| Detours | structure, switch-structural, moves |
| Call families | fade, node, property, geometry, material, actor, decal, LOD segment, tree LOD, tree animation, effect, cell placement, always-render, loaded 3D, switch child |

- The detour families' targets are Address Library ids, read from the game's own database (formats 1, 2 and 5): one set for SE, one for AE, with per-version positions for the call sites inside a function. The store tables are per-version scans.
- Every site is verified before anything is written. A family installs whole or not at all: its call sites' stubs are placed before its detours attach and written after.
- Hooks other plugins installed first are chained, not refused:
  - a vtable slot another plugin swapped: the structure family, `SWF_HOOK_FADE_ON_VISIBLE` and `SWF_HOOK_SWITCH_CHILD_UPDATE` detour the engine's implementation, named in the tables, rather than whatever the slot holds;
  - a call site another plugin rewrote (LOD segments, tree LOD refill, the cells' update passes): SWF's hook calls on to that plugin's.
- The cells' update passes are rewritten in write_call<6>'s form (`call [rip + rel32]`), so a plugin hooking them after SWF chains too.
- A family whose sites changed in any other way is left out, and its capability bit stays clear.

### API

- Events, PRE and POST, with scratch words for each call.
- Filters: `SWF_FILTER_SHOW`, and `SWF_FILTER_CALL` for vetoable calls.
- `NotifyWritten` for a plugin's own writes.
- `SWF_FIELD_MESH`: a geometry's own mesh replaced (its `rendererData`, or that TriShape's buffers, layout or counts), reported before the old mesh is released.
- `SWF_HOOK_FLORA_HARVEST_ALPHAS`: a flora's harvested look, where the engine changes alpha thresholds inline.
- `SWF_HOOK_WATER_NORMALS_UPDATE`: a water material's normal textures, which the engine stores in place as they load.
- `SWF_HOOK_WATER_ADD` and `SWF_HOOK_WATER_FLOWMAP`: a water shape's setup and a cell water's flowmap setup, where the
  engine stores its property's plane, offsets and water flags inline.
- `SWF_HOOK_REFERENCE_ENABLE`, `SWF_HOOK_SET_REFRACTION`, `SWF_HOOK_ALPHA_TEST_REF_CONTROLLER_UPDATE`,
  `SWF_HOOK_EFFECT_SET_MATERIAL_ALPHA` and `SWF_HOOK_EFFECT_DATA_SET`: engine writers that store scene state inline (a faded
  reference's LOD type, a refraction power, an alpha threshold, an effect material's alpha, a property's effect data).
- `SWF_HOOK_ANIMATED_CELL_OBJECTS`: the "Animated cell object update" job, whose POST is the point where every node Havok
  drove during it, and their children, are written.
- `SWF_HOOK_PARTICLES_JOB`: the "Particles" job, whose POST is the point where every particle system it updated, and its
  world bound, is written.
- `SWF_HOOK_UPDATE_CELL_NODE`: one animated reference root's world update, queued by the animated cell object update; it
  writes the root's subtree bounds (particle effects' roots among them).
- `SWF_HOOK_ADD_LIGHT`, `SWF_HOOK_ADD_BSLIGHT` and `SWF_HOOK_REMOVE_LIGHT`: the shadow scene node's light queues, so a client
  keeps its own list of the scene's lights from events. `SWF_HOOK_PROCESS_QUEUED_LIGHTS`: the point once a drawn frame where
  the queues are applied, after the lights' makers finished writing them. `SWF_HOOK_CELL_LIGHT_COLORS`: a cell job's
  weather-driven light colours, stored inline into the NiLights.
- `SWF_HOOK_EFFECT_GET_RENDER_PASSES`: an effect property's render passes, where the engine stores its fade alpha inline.
- `SWF_HOOK_CELL_PLACE_3D`: a reference's 3D placed in its cell's rooms, from the room map and the 3D's world bound at the call.
- `SWF_EVENT_ALWAYS_RENDER`: an object entering or leaving a portal graph's always-render list, the parentless objects the
  graph draws after its rooms (a reference whose 3D touches two or more portals), from each of the list's 4 writers.
- `SWF_EVENT_3D_LOADED`: a reference's 3D complete on the loader thread that built it, before its load task holds it and well
  before the game attaches it.
- `SWF_EVENT_CHILD_DETACHED`: a child taken out of a node's list, after the engine's edit and only if it took the child out, with
  the child held until the event's last callback.
- `SWF_EVENT_CHILDREN_COMPACTED`: the engine closed the gaps in a node's child list (a worn model's after its parts came off),
  which moves children to other slots and is no child edit.
- `SWF_EVENT_MULTIBOUND_MOVED`: a multibound node's world bound became another one, whatever the update's top was: the bounds of
  the cells' object LOD nodes follow from a neighbour's update.
- `SWF_HOOK_OBJECT_UPDATE`: `NiAVObject::Update`, every subtree world update from its top (the task pool's 3D tasks, a
  flickering light's update), so a client sees the writes no job hook brackets.
- `Write` for a plugin's scene writes: SWF makes the store between `SWF_EVENT_SCENE_WRITE`'s PRE and POST (the hidden bit, a geometry's shader and alpha properties, an alpha property's flags), so subscribers see them as they see the engine's writers.
- `SWF_HOOK_SWITCH_CHILD_UPDATE`: `NiSwitchNode::OnVisible`'s update of a newly selected child (its revision marked current and
  its downward update), which the engine makes in the cull, not the world update. `SWF_WRITE_SWITCH_CHILD_CURRENT` makes the
  same write for a plugin that culls without the engine, and fires the hook's events around it as the engine's call does.
- `SiteCount`, `ResolveSite` and `CheckIntegrity`.

### ABI notes

The ABI stays pre-release until 1.0.0, so struct layouts and ids may still change. From 1.0.0:

- the C ABI only grows (`tests/abi_layout.cpp` freezes the layouts);
- new functions go at the end of `SWF_Api`, and `SWF_ABI_MINOR` rises with them;
- event, filter, hook and capability ids are only ever added, never changed.

Within 0.x:

- `SWF_ABI_MINOR` 1 added `CheckIntegrity`.
- `SWF_ABI_MINOR` 2 added `Write` and `SWF_EVENT_SCENE_WRITE`.
- `SWF_ABI_MINOR` 3 added `SWF_MovedEvent::keyKind` (`SWF_MOVED_KEY_*`: whether the key is a reference or a node).
- `SWF_ABI_MINOR` 4 added `SWF_ChildEvent::flags`. `SWF_CHILD_REPARENT` marks the detach an attach or set makes of a child
  that still has a parent, so a client can take the detach and the attach that follows as one move.
- `SWF_ABI_MINOR` 5 added `SWF_HOOK_WATER_NORMALS_UPDATE` to the material calls: the water object's per-frame material
  update, which stores its normal textures into the water material in place once they load.
- `SWF_ABI_MINOR` 6 added `SWF_HOOK_REFERENCE_ENABLE` (node calls), `SWF_HOOK_SET_REFRACTION` (property calls),
  `SWF_HOOK_ALPHA_TEST_REF_CONTROLLER_UPDATE` (material calls), `SWF_HOOK_EFFECT_SET_MATERIAL_ALPHA` and
  `SWF_HOOK_EFFECT_DATA_SET` (effect calls).
- `SWF_ABI_MINOR` 7 added `SWF_HOOK_ANIMATED_CELL_OBJECTS`, `SWF_HOOK_PARTICLES_JOB` and `SWF_HOOK_UPDATE_CELL_NODE` (node calls).
- `SWF_ABI_MINOR` 8 added `SWF_HOOK_ADD_LIGHT`, `SWF_HOOK_ADD_BSLIGHT`, `SWF_HOOK_REMOVE_LIGHT`, `SWF_HOOK_OBJECT_UPDATE`,
  `SWF_HOOK_PROCESS_QUEUED_LIGHTS` and `SWF_HOOK_CELL_LIGHT_COLORS`
  (node calls).
- `SWF_ABI_MINOR` 9 added `SWF_HOOK_EFFECT_GET_RENDER_PASSES` (effect calls): an effect property's render passes, whose
  POST is the point where the fade values it stores inline (the property's alpha) are written.
- `SWF_ABI_MINOR` 10 added `SWF_HOOK_CELL_PLACE_3D` and its family, `SWF_CAP_CELL_PLACEMENT_CALLS`: a reference's 3D
  placed under the room of its cell that holds its world bound centre, from every caller (the 3D attach, the cell's
  AttachReference, actor moves). The hook is a family of its own, so another plugin's patch of it clears only that bit.
- `SWF_ABI_MINOR` 11 added `SWF_EVENT_ALWAYS_RENDER` (`SWF_AlwaysRenderEvent`) and its family, `SWF_CAP_ALWAYS_RENDER`, with
  the list's writers as `SWF_HOOK_PORTAL_GRAPH_COMMIT`, `_ADD`, `_REMOVE` and `_DESTROY`: one event per object whose
  membership a writer changed, after it, from the list before and after the writer.
- `SWF_ABI_MINOR` 12 added `SWF_HOOK_WATER_ADD` and `SWF_HOOK_WATER_FLOWMAP` (property calls): `TESWaterSystem::AddWater`
  and the cell attach's flowmap setup after it, whose POSTs are where a water shape's property holds its plane, offsets and
  water flags. A cell's water is attached to the scene before both calls.
- `SWF_ABI_MINOR` 13 added `SWF_EVENT_3D_LOADED` (`SWF_Loaded3DEvent`) and its family, `SWF_CAP_LOADED_3D`: one call site in
  `QueuedReference::RunLoad3D`. A load that returned no 3D fires nothing. Also `SWF_HOOK_DISMEMBER_SHOW_ALL`
  (node calls): every dismember partition under an object shown, stored inline, as a head attach does on its loader thread.
- `SWF_ABI_MINOR` 14 added `SWF_EVENT_CHILD_DETACHED` (`SWF_ChildEvent`) to the structure family, from the detours it has.
- `SWF_ABI_MINOR` 15 added `SWF_EVENT_CHILDREN_COMPACTED` to the structure family and `SWF_EVENT_MULTIBOUND_MOVED` to the moves
  (both `SWF_NodeEvent`), one detour each.
- `SWF_ABI_MINOR` 16 added `SWF_HOOK_SWITCH_CHILD_UPDATE` and its family, `SWF_CAP_SWITCH_CHILD_CALLS`: a detour of
  `NiSwitchNode::OnVisible` that fires only when the selected child is not current, around that write, made by SWF; and
  `SWF_WRITE_SWITCH_CHILD_CURRENT`, which needs the family.
- `SWF_ABI_MINOR` 18 added `SWF_HOOK_LIGHTING_ACCEPTS_EFFECT_DATA` (property calls): the question a plugin asks before it stores
  effect data on a Lighting property inline, as CommonLib's `NiAVObject::TintScenegraph` does.
- A client asks for the minor it was built with, so it connects only to a provider at least that new.
