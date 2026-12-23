#pragma once

// Settings, read once when the game starts from ShowAllActiveQuestMarkersOnMap.ini next to the
// plugin. The file is written with the defaults if it's missing.

#include "REX/W32/KERNEL32.h"

namespace Settings
{
	inline bool worldMapQuests{ true };
	inline bool localMapQuests{ true };
	inline bool hoverLabels{ true };
	inline bool hoverObjectives{ true };
	inline bool goldOutline{ true };
	inline int  trackedSize{ 100 };
	inline bool clickToTrack{ true };
	inline bool clickAgainToStop{ true };
	inline bool overlappingMarkers{ true };
	inline bool compassNames{ true };
	inline bool compassOtherQuests{ false };  // Krinik: off, the compass shows the tracked quest only
	inline int  compassOtherOpacity{ 45 };
	inline int  nextQuestKey{ 0xDD };      // ]
	inline int  previousQuestKey{ 0xDB };  // [
	inline bool switchMessage{ true };
	inline bool switchObjective{ true };

	inline constexpr std::string_view kDefaults =
		"; Show All Active Quest Markers On Map\r\n"
		"; 1 = on, 0 = off. Restart the game after changing anything here.\r\n"
		"; The values below are the recommended setup. To get them back, delete this file;\r\n"
		"; it's made again when the game starts.\r\n"
		"\r\n"
		"[Map]\r\n"
		"; Show markers for all your quests, not just the tracked one\r\n"
		"AllQuestsOnWorldMap=1\r\n"
		"AllQuestsOnLocalMap=1\r\n"
		"; Show the quest's name when you point at its marker\r\n"
		"HoverLabels=1\r\n"
		"; Also show its objective there\r\n"
		"HoverObjectives=1\r\n"
		"; Give the tracked quest's marker a gold outline\r\n"
		"GoldOutline=1\r\n"
		"; Size of the tracked quest's marker in percent, from 50 to 200. 100 is the game's own size.\r\n"
		"; If you want it to stand out more, try 115 (a little bigger) or 135 (much bigger).\r\n"
		"TrackedMarkerSize=100\r\n"
		"; Click a quest marker to track that quest\r\n"
		"ClickToTrack=1\r\n"
		"; Click the tracked quest's marker again to stop tracking it\r\n"
		"ClickAgainToStop=1\r\n"
		"; Where markers overlap, list every quest there and let each click move to the next one\r\n"
		"OverlappingMarkers=1\r\n"
		"\r\n"
		"[Compass]\r\n"
		"; Show the quest's name next to the distance\r\n"
		"QuestNames=1\r\n"
		"; Also show your other quests, as faint markers\r\n"
		"OtherQuests=0\r\n"
		"; How visible those are, from 10 to 100\r\n"
		"OtherQuestsOpacity=45\r\n"
		"\r\n"
		"[Keys]\r\n"
		"; Switch the tracked quest while playing. Use a letter, a digit, F1 to F24,\r\n"
		"; or one of [ ] ; ' , . / \\ - =   Leave empty for no key.\r\n"
		"NextQuest=]\r\n"
		"PreviousQuest=[\r\n"
		"; Show the quest's name on the screen when you switch\r\n"
		"ShowMessage=1\r\n"
		"; Also show its objective there\r\n"
		"MessageObjective=1\r\n";

	// The Windows key code for a key's name; 0 for none.
	inline int KeyCode(std::wstring a_name)
	{
		for (auto& c : a_name) {
			c = c >= L'a' && c <= L'z' ? static_cast<wchar_t>(c - L'a' + L'A') : c;
		}
		if (a_name.size() == 1) {
			const auto c = a_name[0];
			if ((c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9')) {
				return c;
			}
			constexpr std::pair<wchar_t, int> others[]{
				{ L';', 0xBA }, { L'=', 0xBB }, { L',', 0xBC }, { L'-', 0xBD }, { L'.', 0xBE },
				{ L'/', 0xBF }, { L'[', 0xDB }, { L'\\', 0xDC }, { L']', 0xDD }, { L'\'', 0xDE }
			};
			for (const auto& [name, code] : others) {
				if (c == name) {
					return code;
				}
			}
		} else if ((a_name.size() == 2 || a_name.size() == 3) && a_name[0] == L'F') {
			int number = 0;
			for (const auto c : a_name.substr(1)) {
				if (c < L'0' || c > L'9') {
					return 0;
				}
				number = number * 10 + (c - L'0');
			}
			return number >= 1 && number <= 24 ? 0x6F + number : 0;
		}
		return 0;
	}

	inline void Load()
	{
		wchar_t    exe[1024]{};
		const auto length = REX::W32::GetModuleFileNameW(nullptr, exe, 1024);
		if (length == 0 || length >= 1024) {
			REX::ERROR("can't find the settings file's folder; using the defaults");
			return;
		}
		const auto      path = std::filesystem::path{ exe }.parent_path() / L"obse" / L"plugins" / L"ShowAllActiveQuestMarkersOnMap.ini";
		std::error_code error;
		if (!std::filesystem::exists(path, error) && !error) {
			std::ofstream file{ path, std::ios::binary };
			file << kDefaults;
			file.close();
			REX::INFO("settings file {}", file ? "created" : "couldn't be created; using the defaults");
		}

		const auto number = [&](const wchar_t* a_section, const wchar_t* a_key, int a_default) {
			return static_cast<int>(REX::W32::GetPrivateProfileIntW(a_section, a_key, a_default, path.c_str()));
		};
		const auto toggle = [&](const wchar_t* a_section, const wchar_t* a_key, bool& a_value) {
			a_value = number(a_section, a_key, a_value) != 0;
		};
		const auto key = [&](const wchar_t* a_key, const wchar_t* a_default) {
			wchar_t text[32]{};
			REX::W32::GetPrivateProfileStringW(L"Keys", a_key, a_default, text, 32, path.c_str());
			const auto code = KeyCode(text);
			if (text[0] && !code) {
				REX::ERROR("settings: a key under [Keys] isn't one this plugin knows; it's ignored");
			}
			return code;
		};
		toggle(L"Map", L"AllQuestsOnWorldMap", worldMapQuests);
		toggle(L"Map", L"AllQuestsOnLocalMap", localMapQuests);
		toggle(L"Map", L"HoverLabels", hoverLabels);
		toggle(L"Map", L"HoverObjectives", hoverObjectives);
		toggle(L"Map", L"GoldOutline", goldOutline);
		trackedSize = std::clamp(number(L"Map", L"TrackedMarkerSize", trackedSize), 50, 200);
		toggle(L"Map", L"ClickToTrack", clickToTrack);
		toggle(L"Map", L"ClickAgainToStop", clickAgainToStop);
		toggle(L"Map", L"OverlappingMarkers", overlappingMarkers);
		toggle(L"Compass", L"QuestNames", compassNames);
		toggle(L"Compass", L"OtherQuests", compassOtherQuests);
		compassOtherOpacity = std::clamp(number(L"Compass", L"OtherQuestsOpacity", compassOtherOpacity), 10, 100);
		nextQuestKey = key(L"NextQuest", L"]");
		previousQuestKey = key(L"PreviousQuest", L"[");
		toggle(L"Keys", L"ShowMessage", switchMessage);
		toggle(L"Keys", L"MessageObjective", switchObjective);

		REX::INFO("settings: all quests on world map {:d}, local map {:d}; labels {:d}, objectives {:d}; gold {:d}, size {}%; click {:d}, stop {:d}, overlapping {:d}",
			worldMapQuests, localMapQuests, hoverLabels, hoverObjectives, goldOutline, trackedSize, clickToTrack, clickAgainToStop, overlappingMarkers);
		REX::INFO("settings: compass names {:d}, others {:d} at {}%; keys {:X} {:X}, message {:d}, objective {:d}",
			compassNames, compassOtherQuests, compassOtherOpacity, nextQuestKey, previousQuestKey, switchMessage, switchObjective);
	}
}
