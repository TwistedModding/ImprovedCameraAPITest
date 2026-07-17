#pragma once

// ImprovedCameraSE public modder API.
//
// Copy this header into your own CommonLibSSE plugin to integrate with
// Improved Camera:
//   V1 — third person "Follow" camera and crosshair control: request the
//        camera for a lock-on shot, hand it back, query the last position, or
//        unlock the horseback aim vector. While a consumer owns the camera,
//        Follow yields completely (it stops positioning the camera and the
//        HUD crosshair), so you drive the camera as-is.
//   V2 — camera state queries (Improved Camera's own state machine, including
//        fake first person, which the engine reports as third person) and
//        camera events (state transitions and POV flips).
//
// Acquire the interface with a single SKSE messaging round trip: register a
// loader callback during kPostLoad, then RequestInterface during
// kPostPostLoad, and cast the received instance to the IVImprovedCameraN
// matching the version you were given.

#include <cstdint>
#include <cstring>
#include <functional>

namespace ImprovedCameraAPI {

	constexpr const char* ImprovedCameraPluginName = "ImprovedCameraSE";

	using PluginHandle = SKSE::PluginHandle;
	using NiPoint3 = RE::NiPoint3;

	static constexpr PluginHandle kInvalidPluginHandle = static_cast<PluginHandle>(-1);

	enum class InterfaceVersion : std::uint8_t {
		V1,
		V2,
	};

	enum class APIResult : std::uint8_t {
		// The call succeeded.
		OK,
		// You tried to release a resource you do not own.
		NotOwner,
		// You already own this resource.
		AlreadyOwned,
		// Another plugin currently owns this resource.
		AlreadyTaken,
		// An argument was invalid (e.g. a null callback).
		Invalid,
	};

	// Improved Camera's camera state machine. Values are stable; the first 13
	//    match the engine's RE::CameraState ids.
	enum class CameraType : std::uint32_t {
		FirstPerson = 0,
		Vanity,
		VATS,
		Free,
		IronSight,
		Furniture,
		Transition,
		TweenMenu,
		Animated,
		ThirdPerson,
		Horse,
		Bleedout,
		Dragon,
		// Base Extended
		Crafting,
		Dead,
		HorseMounting,
		HorseDismounting,
		VampirelordTransition,
		WerewolfTransition,
		MapMenu,
		RaceMenu,
		Vampirelord,
		Werewolf,
		Dialogue,
		// Mod Extended
		Sex,
		SexTFC,
		Cinematic,
		// Unknown
		Unknown,
	};

	enum class CameraEventType : std::uint32_t {
		// The camera state machine moved to a new camera.
		StateChanged = 0,
		// Effective first person flipped; also covers fake first person, which
		//    never shows up as an engine POV change.
		POVChanged,
	};

	struct CameraEvent {
		CameraEventType type;
		// The transition endpoints for StateChanged; both hold the active camera for POVChanged.
		CameraType previousCamera;
		CameraType currentCamera;
		// Effective first person (real or fake) after the event.
		bool firstPerson;
	};

	// Fired on the game thread during the camera update — keep it cheap. Read
	//    state from the event fields; interface queries can lag one frame here.
	using CameraEventCallback = void (*)(const CameraEvent& a_event);

	// Improved Camera's modder interface (version 1).
	class IVImprovedCamera1 {
	public:
		// The camera thread (compare with GetCurrentThreadId for the game thread).
		[[nodiscard]] virtual unsigned long GetThreadId() const noexcept = 0;

		// Request/release the player camera; while owned, Follow stands down entirely.
		[[nodiscard]] virtual APIResult RequestCameraControl(PluginHandle a_myHandle) noexcept = 0;
		virtual APIResult ReleaseCameraControl(PluginHandle a_myHandle) noexcept = 0;
		[[nodiscard]] virtual PluginHandle GetCameraOwner() const noexcept = 0;

		// Request/release the HUD crosshair independently of the camera; while owned, the Follow crosshair stops steering.
		[[nodiscard]] virtual APIResult RequestCrosshairControl(PluginHandle a_myHandle) noexcept = 0;
		virtual APIResult ReleaseCrosshairControl(PluginHandle a_myHandle) noexcept = 0;
		[[nodiscard]] virtual PluginHandle GetCrosshairOwner() const noexcept = 0;

		// False if the user has disabled the Follow camera (profile/hotkey).
		[[nodiscard]] virtual bool IsCameraEnabled() const noexcept = 0;

		// Last world position Follow presented (or the live camera when not driving).
		[[nodiscard]] virtual NiPoint3 GetLastCameraPosition() const noexcept = 0;

		// Unlock the horseback aim clamp (forward-semicircle) for mounted archery; persists until reset.
		virtual void EnableUnlockedHorseAim(bool a_enable) noexcept = 0;
	};

	// Improved Camera's modder interface (version 2): camera state queries and events.
	class IVImprovedCamera2 : public IVImprovedCamera1 {
	public:
		// Improved Camera's current camera and the one it left.
		[[nodiscard]] virtual CameraType GetCameraType() const noexcept = 0;
		[[nodiscard]] virtual CameraType GetPreviousCameraType() const noexcept = 0;

		// Effective first person: real, or fake (third person driven as first person).
		[[nodiscard]] virtual bool IsFirstPerson() const noexcept = 0;
		[[nodiscard]] virtual bool IsFakeFirstPerson() const noexcept = 0;

		// False if the user has disabled the first person body.
		[[nodiscard]] virtual bool IsFirstPersonBodyEnabled() const noexcept = 0;

		// The FOV Improved Camera authored for the current camera (worldFOV eases toward it).
		[[nodiscard]] virtual float GetFOV() const noexcept = 0;

		// Camera event subscription, one callback per plugin handle. A callback
		//    may still fire once while an unregister is in flight.
		[[nodiscard]] virtual APIResult RegisterCameraEventCallback(PluginHandle a_myHandle, CameraEventCallback a_callback) noexcept = 0;
		virtual APIResult UnregisterCameraEventCallback(PluginHandle a_myHandle) noexcept = 0;
	};

	// --- SKSE messaging protocol ------------------------------------------

	struct PluginCommand {
		enum class Type : std::uint8_t {
			RequestInterface,
		};

		std::uint32_t header = 0x1C0FCA50;  // Distinguishes this from SKSE core messages.
		Type type;
		void* commandStructure = nullptr;
	};

	struct InterfaceRequest {
		InterfaceVersion interfaceVersion;
	};

	struct PluginResponse {
		enum class Type : std::uint8_t {
			Error,
			InterfaceProvider,
		};

		Type type;
		void* responseData = nullptr;
	};

	struct InterfaceContainer {
		void* interfaceInstance = nullptr;
		InterfaceVersion interfaceVersion;
	};

	using InterfaceLoaderCallback = std::function<void(void* a_interfaceInstance, InterfaceVersion a_interfaceVersion)>;

	// Dispatch an interface request (timing: kPostPostLoad); true if IC was listening.
	[[nodiscard]] inline bool RequestInterface(const SKSE::MessagingInterface* a_messaging, InterfaceVersion a_version = InterfaceVersion::V2) noexcept
	{
		InterfaceRequest request{};
		request.interfaceVersion = a_version;

		PluginCommand command{};
		command.type = PluginCommand::Type::RequestInterface;
		command.commandStructure = &request;

		return a_messaging->Dispatch(0, &command, sizeof(PluginCommand), ImprovedCameraPluginName);
	}

	// Register the interface-pointer callback once (timing: kPostLoad).
	[[nodiscard]] inline bool RegisterInterfaceLoaderCallback(const SKSE::MessagingInterface* a_messaging, InterfaceLoaderCallback&& a_callback) noexcept
	{
		static InterfaceLoaderCallback storedCallback = std::move(a_callback);

		return a_messaging->RegisterListener(
			ImprovedCameraPluginName,
			[](SKSE::MessagingInterface::Message* a_message) {
				if (a_message->sender && std::strcmp(a_message->sender, ImprovedCameraPluginName) != 0) {
					return;
				}
				if (a_message->type != 0 || a_message->dataLen != sizeof(PluginResponse)) {
					return;
				}

				const auto response = reinterpret_cast<PluginResponse*>(a_message->data);
				if (response->type == PluginResponse::Type::InterfaceProvider) {
					const auto container = reinterpret_cast<InterfaceContainer*>(response->responseData);
					storedCallback(container->interfaceInstance, container->interfaceVersion);
				}
			});
	}
}
