#pragma once

// Shows quest names on the compass, next to the distance, and the player's other quests as
// faint markers.
//
// The game names its quest markers "quest_1", "quest_2" and so on, in the order of the list of
// targets it was given. When the interface receives them, it leaves the visible name of every
// such marker empty, so the compass shows only the distance. This fills in that name
// afterwards. The game side (main.cpp) says which quest each number stands for.

#include "UE/F/FText.h"
#include "UE/T/TArray.h"

#include "Hover.h"
#include "Objective.h"
#include "Settings.h"

namespace Compass
{
	// Game version 1.512.105 (Address Library IDs)
	constexpr REL::ID     kUpdateHud{ 409487 };
	constexpr std::size_t kHudTargetsCall = 0x98C;  // asks for the active quest's targets
	constexpr REL::ID     kConvertMarkers{ 310431 };  // the game's markers -> the compass widget's
	constexpr REL::ID     kSetMarkers{ 310428 };
	constexpr std::size_t kSetMarkersCall = 0x2D;
	constexpr REL::ID     kSetMarkersAsync{ 310429 };
	constexpr std::size_t kSetMarkersAsyncCall = 0xAA;
	constexpr REL::ID     kReceiveMarkers{ 304573 };  // interface side, on its main thread
	constexpr std::size_t kPrepareCall = 0x7E;
	constexpr REL::ID     kPrepare{ 310430 };

	struct Marker  // FCompassIconMarker
	{
		UE::FString name;           // 00 internal: "quest_1", "player_target_2", or a place
		UE::FText   localisedName;  // 10 what the player sees
		std::byte   rest[0x18];     // 28 angle, distance, type...
	};
	static_assert(sizeof(Marker) == 0x40);
	static_assert(offsetof(Marker, localisedName) == 0x10);

	struct Shown
	{
		std::vector<std::string> titles;        // by marker number, starting at 1; each a key or text
		std::size_t              tracked{ 0 };  // this many belong to the tracked quest, the rest to others

		bool operator==(const Shown&) const = default;
	};

	inline std::mutex                   lock;
	inline std::shared_ptr<const Shown> shown{ std::make_shared<Shown>() };

	// Game side, on every HUD update.
	inline void Show(Shown a_shown)
	{
		const std::scoped_lock guard{ lock };
		if (*shown != a_shown) {
			shown = std::make_shared<Shown>(std::move(a_shown));
		}
	}

	inline std::shared_ptr<const Shown> Current()
	{
		const std::scoped_lock guard{ lock };
		return shown;
	}

	// The N in "quest_N", or 0 for any other marker.
	inline std::size_t Number(const Marker& a_marker)
	{
		const auto name = UE::GetData(a_marker.name);
		if (!name || UE::GetNum(a_marker.name) <= 6 || std::wcsncmp(name, L"quest_", 6) != 0) {
			return 0;
		}
		std::size_t number = 0;
		for (auto c = name + 6; *c >= L'0' && *c <= L'9' && number < 10000; ++c) {
			number = number * 10 + (*c - L'0');
		}
		return number;
	}

	// Interface side. Can run on a worker thread, as the game's own conversion does. There the
	// game's texts may not be loaded yet, so don't read or keep the name: look it up anew each
	// time, as the game does for places, and leave reading it to the widget that shows it.
	inline void* ConvertMarkers(void* a_hud, void* a_from, UE::TArray<Marker>* a_to)
	{
		static REL::Relocation<void*(void*, void*, UE::TArray<Marker>*)> original{ kConvertMarkers };
		static REL::Relocation<void*(UE::FText*, const std::string*)>    translate{ Objective::kTranslate };
		const auto                                                       result = original(a_hud, a_from, a_to);
		if (!a_to || !Settings::compassNames) {
			return result;
		}
		const auto current = Current();
		for (auto& marker : *a_to) {
			const auto number = Number(marker);
			if (number && number <= current->titles.size() && !current->titles[number - 1].empty()) {
				std::destroy_at(&marker.localisedName);
				translate(&marker.localisedName, &current->titles[number - 1]);  // constructs it

				static std::atomic<bool> logged{ false };
				if (!logged.exchange(true)) {
					REX::INFO("compass: named a quest marker");
				}
			}
		}
		return result;
	}

	// ---- other quests' markers are faint
	inline UE::FNativeFuncPtr originalUpdated{ nullptr };

	inline void FadeOthers(UE::UObject* a_hud)
	{
		const auto compass = Hover::Child(a_hud, "WBP_ModernHud_Compass");
		const auto icons = reinterpret_cast<UE::TArray<UE::UObject*>*>(Hover::Variable(compass, "CompassMarkers", 16));
		const auto markers = reinterpret_cast<UE::TArray<Marker>*>(Hover::Variable(compass, "CompassIconMarkersArray", 16));
		if (!icons || !markers) {
			return;
		}
		const auto current = Current();
		const auto faint = static_cast<float>(Settings::compassOtherOpacity) / 100.0f;
		const auto count = (std::min)(icons->Num(), markers->Num());
		for (std::int32_t i = 0; i < count; ++i) {
			const auto icon = (*icons)[i];
			const auto opacity = Hover::Variable(icon, "RenderOpacity", sizeof(float));
			if (!opacity) {
				continue;
			}
			// The compass reuses its icons, so one that was faint may now be something else.
			const bool other = Number((*markers)[i]) > current->tracked;
			const auto now = Hover::Read<float>(opacity, 0);
			if (other ? now != faint : now == faint && faint != 1.0f) {
				Hover::Call(icon, "SetRenderOpacity", other ? faint : 1.0f);

				static bool logged = false;
				if (!std::exchange(logged, true)) {
					REX::INFO("compass: made another quest's marker faint");
				}
			}
		}
	}

	inline void OnUpdated(UE::UObject* a_hud, UE::FFrame& a_stack, const void* a_result)
	{
		originalUpdated(a_hud, a_stack, a_result);
		FadeOthers(a_hud);
	}

	// Runs just before the interface takes in new markers. The widget may load late or be reloaded.
	inline void* Prepare(void* a_hud)
	{
		static REL::Relocation<void*(void*)> original{ kPrepare };
		static std::uint32_t                 calls = 0;
		if (calls++ % 120 == 0) {
			const auto  widget = UE::StaticFindObject<UE::UClass>(nullptr, nullptr, L"/Game/UI/Modern/HUD/Main/WBP_ModernHud_Main.WBP_ModernHud_Main_C");
			const auto  updated = widget ? widget->FindFunctionByName(UE::FName{ "UpdateCompassIconMarkers" }) : nullptr;
			static bool logged = false;
			if (updated && updated->func && updated->func != OnUpdated && updated->GetOuter() == widget && updated->parmsSize == 16) {
				originalUpdated = updated->func;
				updated->func = OnUpdated;
				if (!std::exchange(logged, true)) {
					REX::INFO("compass: watching for new markers");
				}
			}
		}
		return original(a_hud);
	}
}
