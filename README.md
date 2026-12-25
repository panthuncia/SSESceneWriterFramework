# SceneWriterFramework (SWF)

SWF hooks the engine's scene writers once and gives every SKSE plugin the same view of scene changes: synchronous events, filter points, and a write/notify API.

It ships in two ways:

- **Standalone:** `SceneWriterFramework.dll` in `Data/SKSE/Plugins`.
- **Embedded:** a static library inside another mod. Community Shaders is the first.

Every copy in the process is a candidate. At SKSE `kPostLoad` they elect one provider: the newest copy that supports the running game version. That provider installs the hooks and serves the API to everyone. The algorithm is in [`src/core/Election.h`](src/core/Election.h).

Status: pre-release (0.x). An incompatible change of the ABI raises its major number, and a plugin that the provider does not serve is refused
with a reason. Until 1.0.0 a newer copy may drop an older major, so update both then.

## Licensing

SWF is licensed under [GPL-3.0-or-later](COPYING) with the exceptions in [EXCEPTIONS.md](EXCEPTIONS.md), the same terms as
Community Shaders. The interface headers in [`include/swf`](include/swf) are [MIT](include/swf/LICENSE).

| Use | Files | CMake target | Your plugin's license |
|---|---|---|---|
| Call a provider through the C ABI | `swf/swf.h`, `swf/swf_loader.h` | `swf::interface` | any |
| Call a provider through C++ (engine objects as `void*`) | `swf/swf.hpp` | `swf::interface` | any |
| C++ with CommonLibSSE-NG's types | `swf/swf_commonlib.h` | `swf::commonlib` | GPL |
| Embed SWF (compile its core into your plugin) | `swf/swf_embed.h` and `src/` | `swf::embedded` | GPL |

A plugin under another license uses only the interface headers and lists SceneWriterFramework as a requirement: users install
the standalone plugin, and the plugin connects to whichever provider was elected. EXCEPTIONS.md's Interface Exception says that
using SWF this way does not make the plugin a work based on SWF.

## Game versions

SWF has tables for SE 1.5.97, AE 1.6.1170, AE 1.7.104 and the GOG build AE 1.6.1179, and needs [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
(SWF reads its `Data/SKSE/Plugins/version*-<version>.bin` itself, formats 1, 2 and 5, with no CommonLib). The detour families'
functions and vtables are Address Library ids, one set for SE and one for every AE version; only the call sites inside a function
are positioned per version. Without the database no detour family installs. The store families are per-version offsets from a
program-wide scan of that version's executable, since a store's table must list every store and a scan is the only way to know that
it does. The GOG build is 1.6.1170's code at other addresses: it uses AE's ids and call sites, and its store tables are
1.6.1170's moved site by site and checked against a scan of the GOG executable (`src/tables/Gog_1_6_1179.cpp`).

SKSE loads the standalone plugin on SE 1.5.97 and on every AE version. On a version without tables SWF hooks nothing, writes that to
its log, and `SWF_Connect` returns null.

## Hook families

| Family | Engine sites | Event / filter |
|---|---|---|
| hidden | 464 stores to `NiAVObject::flags` (+0xF4) that can change bit 0 | `SWF_EVENT_HIDDEN`; `SWF_FILTER_SHOW` at the 4 LOD show stores |
| switch-index | 10 stores to `NiSwitchNode::index` (+0x12C) | `SWF_EVENT_SWITCH_INDEX` (on change) |
| fade-reset | 13 inline `BSFadeNode::currentFade` (+0x130) resets | `SWF_EVENT_FADE_RESET` |
| structure | NiNode's 7 child-edit implementations, the classes overriding them, the remove-all, and the closing of a child list's gaps | `SWF_EVENT_CHILD_ATTACHED`, `SWF_EVENT_CHILD_DETACHING`, `SWF_EVENT_CHILD_DETACHED`, `SWF_EVENT_CHILDREN_COMPACTED` |
| switch-structural | NiSwitchNode's own 7 child edits | `SWF_EVENT_SWITCH_STRUCTURAL` |
| moves | 5 reference movers (projectiles' world updates and animation starts among them), the cells' 2 update passes, and the multibound nodes' bound update | `SWF_EVENT_MOVED`; `SWF_EVENT_MULTIBOUND_MOVED` |
| fade / node / property / geometry / material calls | 44 engine functions and vtable slots (see `SWF_HOOK_*` in `swf.h`) | `SWF_EVENT_CALL(hook)`, before and after, with the arguments |
| actor calls | `Actor::SetAlpha` on 3 vtables, and 3 actor move writers | `SWF_EVENT_CALL(hook)` |
| decal calls | the 5 edits of a `BGSDecalNode`'s decal array | `SWF_EVENT_CALL(SWF_HOOK_DECAL_ARRAY_EDIT)` |
| LOD segment calls | object LOD's segment show, hide and show-all, at all 9 of their call sites | `SWF_EVENT_CALL(hook)` |
| tree LOD calls | the tree LOD refill at its 2 call sites, and the instance shape's AddGroup and RemoveGroup | `SWF_EVENT_CALL(hook)` |
| tree animation calls | the tree manager's animation list: add, remove, clear | `SWF_EVENT_CALL(hook)`; `SWF_FILTER_CALL(SWF_HOOK_TREE_ANIM_REMOVE)` |
| effect calls | the effect shader controllers, the effect material's rewrite, the effect property's material alpha, and a shader property's effect data | `SWF_EVENT_CALL(hook)` |
| cell placement calls | the placement of a reference's 3D under one of its interior cell's rooms (`AttachRef3DToMultiBoundOrPortalGraph`) | `SWF_EVENT_CALL(SWF_HOOK_CELL_PLACE_3D)` |
| always-render | the 4 writers of a portal graph's always-render list: the commit of its queues, the add, the remove, the destructor | `SWF_EVENT_ALWAYS_RENDER` per object that entered or left; `SWF_EVENT_CALL(hook)` |
| loaded 3D | the load task's store of `TESObjectREFR::Load3D`'s result, on the loader thread | `SWF_EVENT_3D_LOADED` |
| switch child calls | `NiSwitchNode::OnVisible`'s update of a selected child that is not current, before its cull | `SWF_EVENT_CALL(SWF_HOOK_SWITCH_CHILD_UPDATE)`, only when the child is updated |

The provider checks every site before it writes any of them: store and call-site bytes, and each vtable's RTTI name. A family whose sites another plugin has already changed is left out, and its `SWF_CAP_*` bit stays clear. Each client decides from `GetCaps()` whether it can run.

## Connecting (any license)

`swf::interface` (`cmake/SWFInterface.cmake`) is headers only and needs no other package. Connect at SKSE `kPostPostLoad` or later,
after the election:

```c
#include "swf/swf_loader.h"  /* C or C++ */

const SWF_Api* api = SWF_Connect(SWF_ABI_MINOR);  /* null: SWF not installed, disabled, no table for this game
                                                     version, or a provider that does not serve your headers' ABI */
```

```cpp
#include "swf/swf.hpp"

const swf::Api api = swf::Api::Connect();
if (api.Has(SWF_CAP_STRUCTURE))
	api.Subscribe<SWF_EVENT_CHILD_ATTACHED>(SWF_PHASE_POST, 0, [](const SWF_ChildEvent& event) {
		// event.parent, event.child: on the thread that made the edit
	});
```

`SWF_ConnectOrWhy(SWF_ABI_MINOR, &why)` tells the last case (`SWF_E_UNSUPPORTED`) from the others (`SWF_E_NOT_READY`).

`swf.hpp`'s callbacks take the event's struct (from the event id), and optionally its `swf::Scratch`. A callable with captures is
copied and kept for the life of the process, because a dispatch already running may still call it after `Unsubscribe`.

## CommonLib (GPL)

`swf::commonlib` adds `swf/swf_commonlib.h`. Link CommonLibSSE-NG yourself. It wraps `swf.hpp` with `RE::` types:

```cpp
#include "swf/swf_commonlib.h"

const swf::clib::Api api = swf::clib::Api::Connect();
api.On<SWF_EVENT_CHILD_ATTACHED>(SWF_PHASE_POST, 0, [](const swf::clib::ChildEvent& event) {
	RE::NiNode* parent = event.Parent();
	RE::NiAVObject* child = event.Child();
});
api.On<SWF_EVENT_CALL(SWF_HOOK_FADE_UPDATE)>(SWF_PHASE_PRE, 0, [](const swf::clib::CallEvent& call) {
	auto* fade = call.Arg<RE::BSFadeNode*>(0);
	const float amount = call.Arg<float>(1);
});
api.SetHidden(object, true);  // RE::NiAVObject*
```

## Embedding (GPL)

```cmake
include(extern/SceneWriterFramework/cmake/SWFEmbed.cmake)
target_link_libraries(MyPlugin PRIVATE swf::embedded)
```

```cpp
#include "swf/swf_embed.h"

// SKSE messaging handler
case SKSE::MessagingInterface::kPostLoad:
	swfApi = SWF_Embed_OnPostLoad();  // null: disabled, unsupported runtime, no provider, or one that does not serve your ABI
	break;
```

Of two copies the newer version wins, and between equal versions the one with the newer ABI.
Copies of different ABI majors still elect one provider, so the engine is hooked once. The newest copy wins, also over one whose ABI major
it does not serve. That copy's host gets null from `SWF_Embed_OnPostLoad`, and the log names both versions and which one to update. This
includes copies of ABI major 1, whose own election and clients see this copy through a second export.

## Using the API

Subscribe at SKSE `kPostPostLoad` or later. Check `GetCaps()` first: a family that did not install refuses its subscriptions with
`SWF_E_UNSUPPORTED`.

```cpp
void OnAttached(const SWF_EventHeader* event, uintptr_t* scratch, void* user)
{
	const auto& child = *reinterpret_cast<const SWF_ChildEvent*>(event);
	// child.parent, child.child: on the thread that made the edit
}

SWF_Subscription subscription = 0;
api->Subscribe(SWF_EVENT_CHILD_ATTACHED, SWF_PHASE_POST, 0, &OnAttached, nullptr, &subscription);
```

`Subscribe` and `AddFilter` need the last argument, which gets the handle for `Unsubscribe`. A DLL that has subscribed must stay loaded
for the life of the process, also after `Unsubscribe`: a dispatch already running may still call it.

Events are synchronous: the callback runs on the writing thread, inside the engine's call, before the engine continues. Keep it
short, take no lock the engine might hold, and hand heavy work to your own thread.

**Engine calls.** `SWF_EVENT_CALL(hook)` fires PRE before the engine function and POST after it, with its arguments in
`SWF_CallEvent::args` and, at POST, its result. To compare a value before and after a call, subscribe to both phases: the
`SWF_SCRATCH_WORDS` scratch words passed to the callback are yours, and they carry over from that call's PRE to its POST. Calls
nest, and each has its own scratch.

**Filters.** A filter runs before a write and may veto it by returning nonzero. `SWF_FILTER_SHOW` keeps an object hidden at the
engine's LOD show stores. `SWF_FILTER_CALL(hook)` skips a vetoable call (marked in `swf.h`), with its events, returning 0 to the
caller.

**Your own writes.** SWF sees only the engine's writers. For the fields it can store (the hidden bit, a geometry's shader and
alpha properties, an alpha property's flags: `SWF_WRITE_*`), write through `Write(kind, object, value)` instead of storing them
yourself: SWF makes the store between `SWF_EVENT_SCENE_WRITE`'s PRE and POST and counts the properties' references as the engine
does, so subscribers see your write as they see the engine's. A plugin that culls without the engine's cull, and so without
`NiSwitchNode::OnVisible`, brings a switch's selected child up to date with `Write(SWF_WRITE_SWITCH_CHILD_CURRENT, switch, 0)`:
SWF makes OnVisible's write and fires `SWF_HOOK_SWITCH_CHILD_UPDATE` around it as for the engine's. For any other direct write, by storing to the object or through
CommonLib's inline setters, call `NotifyWritten(object, SWF_FIELD_*)`. Every subscriber to `SWF_EVENT_WRITTEN` then hears of it.

Report after the stores and before releasing what they replaced. A subscriber may know a mesh by its address, and a new shape can
take that address as soon as the old mesh is freed. A plugin that swaps a shape's mesh:

```c
geometry->rendererData = newData;   /* with its vertexDesc and the shape's counts */
if (api)
	api->NotifyWritten(geometry, SWF_FIELD_MESH);
ReleaseRendererData(oldData);
```

**Hides within a frame.** Some engine code hides a node and shows it again within one frame, around the views it should not
appear in. `Main::Draw` hides the first-person skeleton for the main camera's cull and the sun's casters, and shows it again
for the first-person draw. `TESWaterReflections::Update` hides the water shapes and the player's 3D around its reflection faces.
These stores are in the hidden table like any other and each one fires `SWF_EVENT_HIDDEN`, a hide and a show per frame. SWF does
not merge or drop the pair. A client that renders views mid-frame needs the bit those views saw, and only the client knows
which views it draws. A client that reads the live bit at some point in the frame can land between the hide and the show. If it
compares that bit with what it has tracked from the events, it should leave these nodes out.

**Integrity.** `CheckIntegrity(fn, user)` reads every patch back. It reports each one that another plugin has rewritten since SWF
installed it, naming the module the new bytes lead into, and logs it. It repairs nothing. The standalone plugin runs it at
`kDataLoaded`, and an embedding host may run it too.

## Compatibility with other hooks

SWF installs at `kPostLoad`, earlier than most plugins hook. Its stubs live in a block of their own just past the game image,
like a CommonLib trampoline. On a target another plugin also hooks:

- **Detours and other prologue hooks** (Detours, MinHook, CommonLib's `detour_thunk`, hand-rolled ones that copy whole
  instructions) chain in either order. The later hook is the outer one.
- **Vtable swaps** that keep the previous implementation (CommonLib's `write_vfunc`) chain in either order.
- **Vtable swaps made before SWF** chain too: the families that detour a slot's implementation (structure, `FadeOnVisible`, switch child) take
  the engine's function from their tables, not from the slot, so another plugin's swapped-in thunk still calls into SWF's detour.
- **Call sites** chain in either order. A site another plugin rewrote first (`write_call<5>`, or `write_call<6>` at the cells'
  update passes, to code outside the game) becomes SWF's call, and SWF's hook calls on to the plugin's. SWF writes the update
  passes in `write_call<6>`'s form, so a rewrite after SWF's that keeps the current call target chains as well. A site that now
  calls a different function of the game does not match the tables, and the family is left out.
- **A family installs whole or not at all.** Its call sites' stubs are placed before its detours attach, so a failure leaves
  nothing of it in.
- **Unsafe cases.** These break, or hide calls from SWF:
    - a hook installed after SWF that copies a fixed number of prologue bytes, or scans for the original ones;
    - a replacement that never calls the original.

  `CheckIntegrity` names the module behind every patch that changed after install.

The interop test covers each of these combinations.

## User settings

Settings live in `Data/SKSE/Plugins/SceneWriterFramework.ini`:

```ini
[Election]
Disable=0
PinHost=CommunityShaders.dll   ; try this host's copy first
PinVersion=0.2.0               ; or a specific version (major.minor.patch[.build])
```

The log is `Documents/My Games/Skyrim Special Edition/SKSE/SceneWriterFramework.log` (`Skyrim Special Edition GOG` for the GOG build). Every line names the host DLL and SWF version that wrote it.
The standalone plugin adds one `summary:` line after the election, with the game version, the provider and its capabilities.

## Building and testing

```
cmake --preset vs
cmake --build --preset vs-release
ctest --preset vs-release
```

The tests cover the frozen ABI layout and the election, with each scenario in its own process. The scenarios use four host DLLs that embed different versions, plus a client-only DLL written in C. They check:

- that the result doesn't depend on the order hosts run the election;
- version tie-breaking;
- fallback when a candidate fails to activate, and the case where all fail;
- the INI pin and disable settings;
- an unsupported runtime;
- providers of a newer and an older ABI major than a host or client, and the tie between two ABIs at one version;
- a candidate that loads late;
- client-only connection, through the C loader;
- dispatch order;
- `swf.hpp`: typed subscriptions, kept callables, writes and call arguments.

With `-DSWF_V1_HOST=<swf_host_a.dll of a build of commit e556e17>` they also run beside a copy of ABI major 1, elected before or after it,
pinned or not, and check that the engine is hooked once.

A dispatch test subscribes hundreds of subscribers to one event and runs nested PRE/POST calls whose scratch spans several arena blocks.

A detour test runs every detour family against fake vtables carrying real RTTI layouts, real detoured functions, and a synthetic call-site region. It also covers the hooks at call sites and the vetoable call filter.

An interop test hooks SWF's targets the way other plugins do, both before and after SWF, and checks that every hook runs once, in order. It uses Detours, a hand-rolled prologue hook, vtable swaps and call-site rewrites (`write_call<6>` before and after SWF's). It then checks that the integrity check reports exactly the patches rewritten after SWF, and traces each one to its module.

A separate store test runs the stubs themselves. It builds a synthetic image from real table entries, patches it the same way the game would be patched, and executes the patched stores. It checks the stored values, the events, the show veto and site resolution.

A plugin test applies SKSE's version rules to the standalone DLL for each supported game version.

`swf_game_client` (`tests/game`) is an SKSE plugin for a check in the game, on any supported version, with or without other plugins
that embed SWF. It connects, subscribes to every event, writes through SWF, and ends `SWFGameClient.log` with one `PASS` or `FAIL` line
once a world has loaded.

Two tools check a game version's tables against its executable (an unpacked copy: Steam's DRM stub hides the code), without
launching the game:

- `swf_table_check <exe> <se|ae|ae17|gog> <version*-*.bin>` runs every family's verify pass, its targets resolved through that
  version's Address Library database.
- `tools/store_scan.py <exe>` (Python, `pip install capstone`) lists every hidden store, and every fade reset's store-then-bit-14
  site, as table entries. It finds every entry of the SE and AE tables; the AE 1.7.104 tables came from it.
