# ImprovedCameraAPITest

Example consumer and in-game test harness for the **ImprovedCameraSE modder API**.

This SKSE64 plugin does nothing on its own — it connects to a running copy of
[Improved Camera SE](https://github.com/ArranzCNL/ImprovedCameraSE-NG), subscribes to its
camera events, and gives you hotkeys to exercise every call the API offers. Use it to:

- verify an Improved Camera build exposes the API correctly,
- watch camera state transitions and POV flips live in a log, and
- copy working integration code into your own plugin.

## Requirements

- Skyrim Special Edition / Anniversary Edition (1.5.97 – 1.6.x) with [SKSE64](https://skse.silverlock.org/)
- Improved Camera SE with API **V2** support (2.0.0.1829 or later)

## Building

Visual Studio 2022 (v143 toolset) and CMake ≥ 3.24. The first configure clones all
dependencies (CommonLibSSE-NG, spdlog, DirectXTK, xbyak) into `ImprovedCameraAPITest/extern/`,
so it needs network access.

```bat
cmake --preset vs2022-ng
cmake --build --preset vs2022-ng-rel
```

Output: `.bin/x64-release/ImprovedCameraAPITest.dll` (+ `.pdb`). The build targets the
CommonLibSSE-NG (alandtse) variant, so one DLL covers SE, AE and GOG runtimes.

## Installing

Copy `ImprovedCameraAPITest.dll` to `Data/SKSE/Plugins/` (or make it a mod in your mod
manager: `<mod>/SKSE/Plugins/ImprovedCameraAPITest.dll`).

Everything logs to `My Games/Skyrim Special Edition/SKSE/ImprovedCameraAPITest.log`.

## In-game hotkeys

| Key | Action |
|-----|--------|
| **F9**  | Dump every state query (camera type, POV, FOV, ownership, positions) to the log |
| **F10** | Toggle camera control ownership (`RequestCameraControl` / `ReleaseCameraControl`) — while owned, Improved Camera's Follow camera stops positioning the third person camera |
| **F11** | Toggle crosshair control ownership — while owned, the Follow crosshair stops steering the HUD |
| **F12** | Toggle `EnableUnlockedHorseAim` (removes the forward-semicircle clamp on horseback) |

Camera events log as they happen:

```
[Event] StateChanged: ThirdPerson -> FirstPerson (firstPerson=true)
[Event] POVChanged: ThirdPerson (firstPerson=true)
```

That second line is the fake first person flip — the engine still reports third person,
only Improved Camera knows the player is effectively in first person. This event is the
main reason to use the API instead of polling `RE::PlayerCamera`.

---

# Using the API in your own plugin

Everything below is demonstrated in [`src/main.cpp`](ImprovedCameraAPITest/src/main.cpp).

## 1. Copy the header

Copy [`include/api/ImprovedCameraAPI.h`](ImprovedCameraAPITest/include/api/ImprovedCameraAPI.h)
into your project. It is self-contained apart from CommonLibSSE types (`SKSE::PluginHandle`,
`RE::NiPoint3`), which your plugin already has.

## 2. Acquire the interface

One SKSE messaging round trip. Register the loader callback during `kPostLoad`, request the
interface during `kPostPostLoad` (Improved Camera answers synchronously, from inside the
`RequestInterface` call):

```cpp
static ImprovedCameraAPI::IVImprovedCamera2* g_icAPI{ nullptr };

static void OnSKSEMessage(SKSE::MessagingInterface::Message* a_message)
{
    switch (a_message->type) {
        case SKSE::MessagingInterface::kPostLoad: {
            std::ignore = ImprovedCameraAPI::RegisterInterfaceLoaderCallback(SKSE::GetMessagingInterface(),
                [](void* a_interface, ImprovedCameraAPI::InterfaceVersion a_version) {
                    if (a_version >= ImprovedCameraAPI::InterfaceVersion::V2) {
                        g_icAPI = static_cast<ImprovedCameraAPI::IVImprovedCamera2*>(a_interface);
                    }
                });
            break;
        }
        case SKSE::MessagingInterface::kPostPostLoad: {
            // Returns false if Improved Camera is not loaded.
            std::ignore = ImprovedCameraAPI::RequestInterface(SKSE::GetMessagingInterface(),
                ImprovedCameraAPI::InterfaceVersion::V2);
            break;
        }
    }
}
```

Cast the received instance to the `IVImprovedCameraN` matching the version you were given:
request V1 and you get a `IVImprovedCamera1*`, request V2 from an Improved Camera that
supports it and you get a `IVImprovedCamera2*` (which derives from V1, so all V1 calls are
available on it). Requesting a version newer than the installed Improved Camera speaks gets
an error response and your loader callback never fires — treat a null interface as "API
unavailable".

## 3. Interface reference

### V1 — Follow camera / crosshair control

| Call | Description |
|------|-------------|
| `RequestCameraControl(handle)` / `ReleaseCameraControl(handle)` | Take/return the third person camera. While owned, Improved Camera's Follow camera yields completely — it stops positioning the camera, so you drive the engine camera as-is (lock-on cameras, cutscene shots). |
| `GetCameraOwner()` | Plugin handle of the current owner, or `kInvalidPluginHandle`. |
| `RequestCrosshairControl(handle)` / `ReleaseCrosshairControl(handle)` / `GetCrosshairOwner()` | Same, for the HUD crosshair steering. |
| `IsCameraEnabled()` | False if the user disabled the Follow camera (profile/hotkey). |
| `GetLastCameraPosition()` | Last world position Follow presented (or the live camera when Follow isn't driving). |
| `EnableUnlockedHorseAim(bool)` | Unlock the horseback aim clamp for mounted archery; persists until reset. |
| `GetThreadId()` | The game thread id (compare with `GetCurrentThreadId()`). |

Ownership calls return an `APIResult`: `OK`, `NotOwner` (released something you don't own),
`AlreadyOwned` (you own it already), `AlreadyTaken` (another plugin owns it), `Invalid`
(bad argument). Pass your own handle from `SKSE::GetPluginHandle()`.

### V2 — camera state queries

| Call | Description |
|------|-------------|
| `GetCameraType()` | Improved Camera's current camera state (see below). |
| `GetPreviousCameraType()` | The camera state it left last. |
| `IsFirstPerson()` | Effective first person: real **or** fake first person. |
| `IsFakeFirstPerson()` | True only in fake first person (third person camera driven as first person, IFPV-style — the engine reports `ThirdPerson` the whole time). |
| `IsFirstPersonBodyEnabled()` | False if the user disabled the first person body. |
| `GetFOV()` | The FOV Improved Camera authored for the current camera; the engine's `worldFOV` eases toward it. |

`ImprovedCameraAPI::CameraType` is Improved Camera's own state machine, a superset of the
engine's: the first 13 values (`FirstPerson` … `Dragon`) match the engine's
`RE::CameraState` ids, followed by derived states (`Crafting`, `Dead`, `HorseMounting`,
`HorseDismounting`, `VampirelordTransition`, `WerewolfTransition`, `MapMenu`, `RaceMenu`,
`Vampirelord`, `Werewolf`, `Dialogue`) and mod states (`Sex`, `SexTFC`, `Cinematic`).
Values are stable across releases; new values are only ever appended.

Queries are safe from any thread (they read an atomic snapshot published once per frame).

### V2 — camera events

```cpp
static void OnCameraEvent(const ImprovedCameraAPI::CameraEvent& a_event)
{
    if (a_event.type == ImprovedCameraAPI::CameraEventType::POVChanged) {
        // a_event.firstPerson just flipped (covers fake first person)
    }
}

g_icAPI->RegisterCameraEventCallback(SKSE::GetPluginHandle(), OnCameraEvent);
```

| Event | Fires when | Fields |
|-------|-----------|--------|
| `StateChanged` | Improved Camera's state machine moves to a new camera | `previousCamera` → `currentCamera`, `firstPerson` after the change |
| `POVChanged` | Effective first person flips — including fake first person, which never shows up as an engine POV change | `previousCamera == currentCamera` = the active camera, `firstPerson` = the new POV |

Rules:

- One callback per plugin handle; `UnregisterCameraEventCallback(handle)` removes it.
- Callbacks are **plain function pointers** (no `std::function`), so they are safe across
  DLL boundaries.
- Events fire on the **game thread**, during Improved Camera's camera update — keep the
  callback cheap, and prefer the event's fields over interface queries inside it
  (`StateChanged` fires before the frame's snapshot publishes, so queries can lag one frame).
- Registering/unregistering from inside a callback is safe. A callback may still fire once
  while an unregister is in flight from another thread.

## 4. Version negotiation

- `InterfaceVersion::V1` requests always succeed against any API-capable Improved Camera
  and return the V1 interface — old integrations keep working unchanged.
- `InterfaceVersion::V2` requests return the V2 interface on 2.0.0.1829+.
- Unknown newer versions get a `PluginResponse::Type::Error` response (no interface).
- `APIResult` and `CameraType` values are append-only; the `CameraEvent` struct only grows
  with a new interface version.

## License

MIT. `ImprovedCameraAPI.h` is part of
[Improved Camera SE](https://github.com/ArranzCNL/ImprovedCameraSE-NG) (MIT) and is
redistributed here unmodified.
