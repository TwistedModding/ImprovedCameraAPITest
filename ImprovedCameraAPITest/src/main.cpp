// ImprovedCameraAPITest — example consumer and test harness for the
// ImprovedCameraSE modder API (api/ImprovedCameraAPI.h).
//
// Demonstrates the full integration flow:
//   1. kPostLoad      — register the interface loader callback.
//   2. kPostPostLoad  — request the V2 interface.
//   3. On receipt     — subscribe to camera events (StateChanged / POVChanged).
//   4. In game        — hotkeys exercise the V1 control surface and dump the
//                       V2 state queries. Everything logs to
//                       My Games/Skyrim Special Edition/SKSE/ImprovedCameraAPITest.log

#include "version.h"

#include "api/ImprovedCameraAPI.h"

#include <REX/W32/KERNEL32.h>
#include <spdlog/sinks/basic_file_sink.h>

#define SKSE_API extern "C" __declspec(dllexport)

namespace APITEST {

	static ImprovedCameraAPI::IVImprovedCamera2* g_icAPI{ nullptr };
	static SKSE::PluginHandle g_pluginHandle{ ImprovedCameraAPI::kInvalidPluginHandle };

	static void InitLog()
	{
		auto path = SKSE::log::log_directory();
		if (!path) {
			return;
		}
		*path /= "ImprovedCameraAPITest.log";

		auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(path->string(), true);
		auto logger = std::make_shared<spdlog::logger>("global", std::move(sink));
		logger->set_level(spdlog::level::info);
		logger->flush_on(spdlog::level::info);
		spdlog::set_default_logger(std::move(logger));
		spdlog::set_pattern("[%H:%M:%S.%e] %v");
	}

	[[nodiscard]] static std::string_view CameraTypeName(ImprovedCameraAPI::CameraType a_type) noexcept
	{
		using CameraType = ImprovedCameraAPI::CameraType;

		switch (a_type) {
			case CameraType::FirstPerson:           return "FirstPerson";
			case CameraType::Vanity:                return "Vanity";
			case CameraType::VATS:                  return "VATS";
			case CameraType::Free:                  return "Free";
			case CameraType::IronSight:             return "IronSight";
			case CameraType::Furniture:             return "Furniture";
			case CameraType::Transition:            return "Transition";
			case CameraType::TweenMenu:             return "TweenMenu";
			case CameraType::Animated:              return "Animated";
			case CameraType::ThirdPerson:           return "ThirdPerson";
			case CameraType::Horse:                 return "Horse";
			case CameraType::Bleedout:              return "Bleedout";
			case CameraType::Dragon:                return "Dragon";
			case CameraType::Crafting:              return "Crafting";
			case CameraType::Dead:                  return "Dead";
			case CameraType::HorseMounting:         return "HorseMounting";
			case CameraType::HorseDismounting:      return "HorseDismounting";
			case CameraType::VampirelordTransition: return "VampirelordTransition";
			case CameraType::WerewolfTransition:    return "WerewolfTransition";
			case CameraType::MapMenu:               return "MapMenu";
			case CameraType::RaceMenu:              return "RaceMenu";
			case CameraType::Vampirelord:           return "Vampirelord";
			case CameraType::Werewolf:              return "Werewolf";
			case CameraType::Dialogue:              return "Dialogue";
			case CameraType::Sex:                   return "Sex";
			case CameraType::SexTFC:                return "SexTFC";
			case CameraType::Cinematic:             return "Cinematic";
			default:                                return "Unknown";
		}
	}

	[[nodiscard]] static std::string_view ResultName(ImprovedCameraAPI::APIResult a_result) noexcept
	{
		using APIResult = ImprovedCameraAPI::APIResult;

		switch (a_result) {
			case APIResult::OK:           return "OK";
			case APIResult::NotOwner:     return "NotOwner";
			case APIResult::AlreadyOwned: return "AlreadyOwned";
			case APIResult::AlreadyTaken: return "AlreadyTaken";
			case APIResult::Invalid:      return "Invalid";
			default:                      return "?";
		}
	}

	// Fired by Improved Camera on the game thread during its camera update.
	static void OnCameraEvent(const ImprovedCameraAPI::CameraEvent& a_event)
	{
		switch (a_event.type) {
			case ImprovedCameraAPI::CameraEventType::StateChanged: {
				SKSE::log::info("[Event] StateChanged: {} -> {} (firstPerson={})",
					CameraTypeName(a_event.previousCamera), CameraTypeName(a_event.currentCamera), a_event.firstPerson);
				break;
			}
			case ImprovedCameraAPI::CameraEventType::POVChanged: {
				SKSE::log::info("[Event] POVChanged: {} (firstPerson={})",
					CameraTypeName(a_event.currentCamera), a_event.firstPerson);
				break;
			}
			default: {
				SKSE::log::info("[Event] Unknown event type {}", static_cast<std::uint32_t>(a_event.type));
				break;
			}
		}
	}

	// F9 — one-shot dump of every query the interface offers.
	static void DumpState()
	{
		if (!g_icAPI) {
			return;
		}

		const auto position = g_icAPI->GetLastCameraPosition();
		SKSE::log::info("[Dump] camera={} previous={} firstPerson={} fakeFirstPerson={} bodyEnabled={} fov={:.1f}",
			CameraTypeName(g_icAPI->GetCameraType()), CameraTypeName(g_icAPI->GetPreviousCameraType()),
			g_icAPI->IsFirstPerson(), g_icAPI->IsFakeFirstPerson(), g_icAPI->IsFirstPersonBodyEnabled(), g_icAPI->GetFOV());
		SKSE::log::info("[Dump] followEnabled={} lastPosition=({:.1f}, {:.1f}, {:.1f}) cameraOwner={:#x} crosshairOwner={:#x} gameThread={}",
			g_icAPI->IsCameraEnabled(), position.x, position.y, position.z,
			g_icAPI->GetCameraOwner(), g_icAPI->GetCrosshairOwner(),
			g_icAPI->GetThreadId() == REX::W32::GetCurrentThreadId());
	}

	// Hotkeys (DIK scan codes): F9 dump, F10/F11 toggle camera/crosshair
	//    ownership, F12 toggle the horseback aim unlock.
	class InputHandler final : public RE::BSTEventSink<RE::InputEvent*> {

	public:
		static InputHandler* GetSingleton()
		{
			static InputHandler singleton;
			return &singleton;
		}

		RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_event, RE::BSTEventSource<RE::InputEvent*>*) override
		{
			if (!a_event || !g_icAPI) {
				return RE::BSEventNotifyControl::kContinue;
			}

			for (auto event = *a_event; event; event = event->next) {
				const auto buttonEvent = event->AsButtonEvent();
				if (!buttonEvent || event->GetDevice() != RE::INPUT_DEVICE::kKeyboard || !buttonEvent->IsDown()) {
					continue;
				}

				switch (buttonEvent->GetIDCode()) {
					case 0x43: {  // F9
						DumpState();
						break;
					}
					case 0x44: {  // F10
						const auto releasing = m_ownCamera;
						const auto result = releasing ? g_icAPI->ReleaseCameraControl(g_pluginHandle) : g_icAPI->RequestCameraControl(g_pluginHandle);
						if (result == ImprovedCameraAPI::APIResult::OK) {
							m_ownCamera = !m_ownCamera;
						}
						SKSE::log::info("[Hotkey] {}CameraControl: {}", releasing ? "Release" : "Request", ResultName(result));
						break;
					}
					case 0x57: {  // F11
						const auto releasing = m_ownCrosshair;
						const auto result = releasing ? g_icAPI->ReleaseCrosshairControl(g_pluginHandle) : g_icAPI->RequestCrosshairControl(g_pluginHandle);
						if (result == ImprovedCameraAPI::APIResult::OK) {
							m_ownCrosshair = !m_ownCrosshair;
						}
						SKSE::log::info("[Hotkey] {}CrosshairControl: {}", releasing ? "Release" : "Request", ResultName(result));
						break;
					}
					case 0x58: {  // F12
						m_unlockedHorseAim = !m_unlockedHorseAim;
						g_icAPI->EnableUnlockedHorseAim(m_unlockedHorseAim);
						SKSE::log::info("[Hotkey] EnableUnlockedHorseAim({})", m_unlockedHorseAim);
						break;
					}
				}
			}
			return RE::BSEventNotifyControl::kContinue;
		}

	private:
		bool m_ownCamera{ false };
		bool m_ownCrosshair{ false };
		bool m_unlockedHorseAim{ false };
	};

	static void OnInterfaceReceived(void* a_interface, ImprovedCameraAPI::InterfaceVersion a_version)
	{
		if (a_version < ImprovedCameraAPI::InterfaceVersion::V2) {
			SKSE::log::info("Received Improved Camera interface V{} — V2 required, API disabled", static_cast<std::uint32_t>(a_version) + 1);
			return;
		}

		g_icAPI = static_cast<ImprovedCameraAPI::IVImprovedCamera2*>(a_interface);
		SKSE::log::info("Received Improved Camera interface V{}", static_cast<std::uint32_t>(a_version) + 1);

		const auto result = g_icAPI->RegisterCameraEventCallback(g_pluginHandle, OnCameraEvent);
		SKSE::log::info("RegisterCameraEventCallback: {}", ResultName(result));
	}

	static void OnSKSEMessage(SKSE::MessagingInterface::Message* a_message)
	{
		switch (a_message->type) {

			case SKSE::MessagingInterface::kPostLoad: {
				if (!ImprovedCameraAPI::RegisterInterfaceLoaderCallback(SKSE::GetMessagingInterface(), OnInterfaceReceived)) {
					SKSE::log::info("Failed to register the interface loader callback");
				}
				break;
			}
			case SKSE::MessagingInterface::kPostPostLoad: {
				if (!ImprovedCameraAPI::RequestInterface(SKSE::GetMessagingInterface(), ImprovedCameraAPI::InterfaceVersion::V2)) {
					SKSE::log::info("Improved Camera is not loaded (or has no API support)");
				}
				break;
			}
			case SKSE::MessagingInterface::kInputLoaded: {
				if (auto inputManager = RE::BSInputDeviceManager::GetSingleton()) {
					inputManager->AddEventSink(InputHandler::GetSingleton());
				}
				break;
			}
			case SKSE::MessagingInterface::kDataLoaded: {
				SKSE::log::info("Data loaded — initial state:");
				DumpState();
				break;
			}
		}
	}
}

#if defined(SKYRIM_SUPPORT_AE) || defined(SKYRIM_SUPPORT_NG)
SKSE_API constinit auto SKSEPlugin_Version = []() noexcept {
	SKSE::PluginVersionData pluginData{};

	pluginData.PluginName(VERSION_PRODUCTNAME_STR);
	pluginData.PluginVersion(REL::Version(VERSION_MAJOR, VERSION_MINOR, VERSION_REVISION, VERSION_BUILD));
	pluginData.AuthorName(VERSION_AUTHOR_STR);
	pluginData.UsesAddressLibrary();
	pluginData.UsesNoStructs();

	return pluginData;
}();
#endif

#if !defined(SKYRIM_SUPPORT_AE) || defined(SKYRIM_SUPPORT_NG)
SKSE_API bool SKSEPlugin_Query(const SKSE::QueryInterface* a_skse, SKSE::PluginInfo* a_pluginInfo)
{
	a_pluginInfo->infoVersion = SKSE::PluginInfo::kVersion;
	a_pluginInfo->name = VERSION_PRODUCTNAME_STR;
	a_pluginInfo->version = REL::Version(VERSION_MAJOR, VERSION_MINOR, VERSION_REVISION, VERSION_BUILD).pack();

	return !a_skse->IsEditor();
}
#endif

SKSE_API bool SKSEPlugin_Load(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse, false);
	APITEST::g_pluginHandle = SKSE::GetPluginHandle();

	APITEST::InitLog();
	SKSE::log::info("{} v{} loaded (runtime {})", VERSION_PRODUCTNAME_STR, VERSION_STR, a_skse->RuntimeVersion().string("."));

	SKSE::GetMessagingInterface()->RegisterListener(APITEST::OnSKSEMessage);
	return true;
}
