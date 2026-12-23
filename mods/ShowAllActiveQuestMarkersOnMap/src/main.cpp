// ShowAllActiveQuestMarkersOnMap: shows map markers for every current quest in Oblivion Remastered.
//
// The map screens call PlayerCharacter::GetQuestTargets() and draw one quest icon per entry.
// This plugin redirects only those two calls (world map, local map) to a list of its own.
// The player's own target list is never changed, so the compass still points only to the
// tracked quest and the game's quest logic behaves as before. The active quest changes only
// when the player clicks a quest marker or presses a key for it, through the function the
// journal uses. The compass also shows quest names and, if wanted, the other quests; for that
// its own call to GetQuestTargets() is redirected too. See Compass.h, and Settings.h for what
// can be turned off.

#include "Compass.h"
#include "Hover.h"
#include "Message.h"
#include "Settings.h"

extern "C"
{
	__declspec(dllimport) short __stdcall         GetAsyncKeyState(int);
	__declspec(dllimport) void* __stdcall         GetForegroundWindow();
	__declspec(dllimport) unsigned long __stdcall GetWindowThreadProcessId(void*, unsigned long*);
	__declspec(dllimport) unsigned long __stdcall GetCurrentProcessId();
}
#pragma comment(lib, "user32.lib")

namespace
{
	using TargetList = RE::BSSimpleList<RE::TESQuestTarget*>;
	using GetTargets_t = void*(RE::PlayerCharacter*);
	using BuildTargets_t = void(RE::TESQuest*, void*);

	// Game version 1.512.105 (Address Library IDs)
	constexpr REL::ID kGetQuestTargets{ 406821 };    // returns the active quest's list
	constexpr REL::ID kBuildQuestTargets{ 409287 };  // clears a list, then fills it with a quest's valid targets
	constexpr REL::ID kGetTargetRef{ 409243 };       // target -> the object or person it points at
	constexpr REL::ID kAddIcon{ 404904 };
	constexpr REL::ID kGrowIcons{ 404894 };
	constexpr REL::ID kConstructString{ 135224 };    // std::string(text, length), game's allocator
	constexpr REL::ID kReceiveIcons{ 304048 };            // interface side: turns MapIcons into widgets' properties
	constexpr REL::ID kMakeName{ 112051 };                // FName(const wchar_t*, find type)
	constexpr REL::ID kRefreshLocalMap{ 404993 };
	constexpr REL::ID kRefreshWorldMap{ 404996 };
	constexpr std::size_t kLocalMapCall = 0x8E5;
	constexpr std::size_t kWorldMapCall = 0xC40;
	constexpr std::size_t kStageItemQuest = 0xB0;  // TESQuestStageItem -> its TESQuest
	constexpr std::size_t kStageItemDate = 0xA8;   // -> day of the year, year; null if not in the journal
	constexpr REL::ID kGetLogText{ 409234 };       // the journal text of a TESQuestStageItem

	// Inside the world map's loop over quest targets
	constexpr std::size_t kTargetRefCall = 0xC7F;  // looks up the target being drawn
	constexpr std::size_t kAddIconCall = 0x1056;   // adds the finished icon to the list
	constexpr std::size_t kGrowIconsCall = 0x1073;  // same, when the list has to grow

	// The same steps in the local map's loop
	constexpr std::size_t kLocalTargetRefCall = 0x920;  // skipped for a target behind a door
	constexpr std::size_t kLocalPositionCall = 0x937;   // asks the target, or the door to it, where it is
	constexpr std::size_t kLocalAddIconCall = 0xA71;
	constexpr std::size_t kLocalGrowIconsCall = 0xA8E;
	constexpr std::size_t kPositionFunction = 0x318;    // in the virtual table of every object in the world
	constexpr std::size_t kTargetDoor = 0x20;           // TESQuestTarget -> the door that leads to it

	// Clicking a quest in the journal, and what that does
	constexpr REL::ID     kQuestClicked{ 405134 };     // receives the click from the interface
	constexpr std::size_t kClickRowCall = 0x52;
	constexpr REL::ID     kClickRow{ 404946 };         // (menu, row in the journal's list)
	constexpr REL::ID     kSetActiveQuest{ 406946 };   // (player, quest)
	constexpr REL::ID     kUpdateQuestPanel{ 404981 };  // (menu): the active quest shown on the map
	constexpr REL::ID     kGetViewModel{ 106040 };
	constexpr REL::ID     kShowMessage{ 405109 };  // (text, seconds, picture, sound)
	constexpr std::size_t kViewModelCall = 0x2A;       // in kReceiveIcons
	constexpr std::size_t kQuestFlags = 0x78;
	constexpr std::uint8_t kQuestCompleted = 2;

	constexpr std::size_t kIconKeyCall = 0x14C;     // in kReceiveIcons: makes the widget's internal name

	// One icon as the game hands it to the map screen
	struct MapIcon
	{
		float         x, y;               // 00
		std::uint64_t name[4];            // 08 std::string owned by the game
		std::int32_t  type;               // 28
		bool          fastTravelEnabled;  // 2C
		std::int32_t  depth;              // 30
		bool          hoverable;          // 34
		bool          throughDoor;        // 35
		float         rotation;           // 38
		std::uint64_t address[4];         // 40 std::string; empty means clicks are ignored
	};
	static_assert(sizeof(MapIcon) == 0x60);
	static_assert(offsetof(MapIcon, hoverable) == 0x34);
	static_assert(offsetof(MapIcon, address) == 0x40);
	constexpr std::int32_t kQuestIcon = 13;
	constexpr std::size_t  kQuestTitle = 0x68;

	struct Node
	{
		void* item;
		Node* next;
	};
	static_assert(sizeof(Node) == sizeof(TargetList));

	constexpr std::size_t kMaxTargets = 256;
	constexpr std::size_t kMaxLog = 4000;

	Node scratch{};                      // filled and freed by the game's own function
	Node combined[kMaxTargets]{};        // ours; the map only reads it

	std::unordered_map<const void*, RE::TESQuest*> questOf;  // target -> its quest
	const void*                                    drawing{ nullptr };
	const Node*                                    upcoming{ nullptr };  // local map: the targets it has yet to draw
	const void*                                    lookedUp{ nullptr };  // local map: the target it just looked up
	std::set<std::wstring, std::less<>>            titles;  // every title we've put on an icon
	std::mutex                                     titlesLock;

	template <class T>
	T ReadAt(const void* a_base, std::size_t a_offset)
	{
		return *reinterpret_cast<const T*>(static_cast<const std::byte*>(a_base) + a_offset);
	}

	void* BuildCombinedList(RE::PlayerCharacter* a_player, std::string_view a_map, bool a_all)
	{
		static REL::Relocation<BuildTargets_t*> build{ kBuildQuestTargets };
		const auto                              start = std::chrono::steady_clock::now();

		// The active quest first, then every other quest with a journal entry if wanted.
		std::vector<RE::TESQuest*> quests;
		if (a_player->activeQuest) {
			quests.push_back(a_player->activeQuest);
		}
		std::size_t entries = 0;
		for (auto node = reinterpret_cast<const Node*>(&a_player->listQuestLog); a_all && node && entries < kMaxLog; node = node->next, ++entries) {
			const auto quest = node->item ? ReadAt<RE::TESQuest*>(node->item, kStageItemQuest) : nullptr;
			if (quest && std::ranges::find(quests, quest) == quests.end()) {
				quests.push_back(quest);
			}
		}

		Objective::tracked = Objective::Number(a_player->activeQuest);

		std::vector<void*> targets;
		questOf.clear();
		drawing = nullptr;
		std::string        details;
		for (const auto quest : quests) {
			if (quest->GetFormType() != RE::FormType::Quest) {
				REX::ERROR("journal entry doesn't lead to a quest; layout differs, using the game's own list");
				return nullptr;
			}
			build(quest, &scratch);
			std::size_t found = 0;
			for (auto node = &scratch; node && node->item && targets.size() < kMaxTargets; node = node->next) {
				if (std::ranges::find(targets, node->item) == targets.end()) {
					targets.push_back(node->item);
					questOf.emplace(node->item, quest);
					++found;
				}
			}
			if (found || quest == a_player->activeQuest) {
				const auto id = reinterpret_cast<const char* const*>(&quest->formEditorID);
				details += std::format("\n      {}{} stage {}: {} marker(s)", *id ? *id : "?", quest == a_player->activeQuest ? " [active]" : "", quest->currentStage, found);
			}
		}

		combined[0] = {};
		for (std::size_t i = 0; i < targets.size(); ++i) {
			combined[i] = { targets[i], i + 1 < targets.size() ? &combined[i + 1] : nullptr };
		}

		static std::map<std::string, std::string, std::less<>> lastOf;
		auto&                                                  last = lastOf[std::string{ a_map }];
		if (details != last) {
			const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			REX::INFO("{}: {} journal entries, {} quests, {} markers, {:.1f} ms{}", a_map, entries, quests.size(), targets.size(), ms, details);
			last = std::move(details);
		}
		return combined;
	}

	void* GetTargetsFor(RE::PlayerCharacter* a_player, std::string_view a_map, bool a_all)
	{
		static REL::Relocation<GetTargets_t*> original{ kGetQuestTargets };
		const auto                            own = original(a_player);
		if (!a_player) {
			return own;
		}
		const auto list = BuildCombinedList(a_player, a_map, a_all);
		return list ? list : own;
	}

	void* WorldMapTargets(RE::PlayerCharacter* a_player) { return GetTargetsFor(a_player, "world map", Settings::worldMapQuests); }
	void* LocalMapTargets(RE::PlayerCharacter* a_player)
	{
		const auto list = GetTargetsFor(a_player, "local map", Settings::localMapQuests);
		upcoming = list == combined ? combined : nullptr;
		lookedUp = nullptr;
		return list;
	}

	// ---- hover labels: name each quest icon after its quest, just before it's added
	void* DrawingTarget(void* a_target, bool a_resolve)
	{
		static REL::Relocation<void*(void*, bool)> original{ kGetTargetRef };
		drawing = a_target;
		return original(a_target, a_resolve);
	}

	// ---- the compass, and switching quests with a key
	struct HudQuest
	{
		RE::TESQuest*      quest;
		std::vector<void*> targets;
	};
	std::vector<HudQuest> hudQuests;                   // every current quest, in the quest log's order
	Node                  hudScratch{};                // filled and freed by the game's own function
	Node                  hudCombined[kMaxTargets]{};  // ours; the HUD only reads it, also in its next update

	std::string TitleOf(const RE::TESQuest* a_quest)
	{
		const auto title = a_quest ? ReadAt<const char*>(a_quest, kQuestTitle) : nullptr;
		return title ? title : "";
	}

	// Every quest of the journal that isn't over, in the journal's order. One walk through the list, no search for places.
	std::vector<RE::TESQuest*> CurrentQuests(RE::PlayerCharacter* a_player)
	{
		std::vector<RE::TESQuest*> quests;
		std::size_t                entries = 0;
		for (auto node = reinterpret_cast<const Node*>(&a_player->listQuestLog); node && entries < kMaxLog; node = node->next, ++entries) {
			const auto quest = node->item ? ReadAt<RE::TESQuest*>(node->item, kStageItemQuest) : nullptr;
			if (quest && quest->GetFormType() == RE::FormType::Quest && !(ReadAt<std::uint8_t>(quest, kQuestFlags) & kQuestCompleted) &&
				std::ranges::find(quests, quest) == quests.end()) {
				quests.push_back(quest);
			}
		}
		return quests;
	}

	// Finding a quest's targets takes a while, so look at one quest at a time, ten times a second.
	// Krinik: only for the faint markers of the other quests. The keys look when they are pressed.
	void RefreshHudQuests(RE::PlayerCharacter* a_player)
	{
		static REL::Relocation<BuildTargets_t*> build{ kBuildQuestTargets };
		static std::size_t                      next = 0;
		static std::chrono::steady_clock::time_point last{};
		const auto                              now = std::chrono::steady_clock::now();
		if (now - last < std::chrono::milliseconds{ 100 }) {
			return;
		}
		last = now;

		std::vector<HudQuest> current;
		for (const auto quest : CurrentQuests(a_player)) {
			const auto known = std::ranges::find(hudQuests, quest, &HudQuest::quest);
			current.push_back(known != hudQuests.end() ? *known : HudQuest{ quest, {} });
		}
		hudQuests = std::move(current);
		if (hudQuests.empty()) {
			return;
		}

		auto& item = hudQuests[next++ % hudQuests.size()];
		item.targets.clear();
		build(item.quest, &hudScratch);
		for (auto node = &hudScratch; node && node->item && item.targets.size() < kMaxTargets; node = node->next) {
			item.targets.push_back(node->item);
		}
	}

	// What the compass points at for this target: the door to it, or the target itself.
	const void* PlaceOf(void* a_target)
	{
		static REL::Relocation<void*(void*, bool)> getRef{ kGetTargetRef };
		const auto                                 door = ReadAt<const void*>(a_target, kTargetDoor);
		return door ? door : getRef(a_target, true);
	}

	bool IsGameInFront()
	{
		unsigned long process = 0;
		GetWindowThreadProcessId(GetForegroundWindow(), &process);
		return process == GetCurrentProcessId();
	}

	std::string LatestLogText(RE::TESQuest* a_quest);

	// Track the next or previous quest that has a marker.
	// Krinik: found now, at the press of the key, from the tracked quest on until one has a place. The original kept a list ready
	// for this moment and asked the game for the places of one quest ten times a second, up to 17 ms at once.
	void SwitchQuest(RE::PlayerCharacter* a_player, int a_step)
	{
		static REL::Relocation<BuildTargets_t*> build{ kBuildQuestTargets };
		const auto                              start = std::chrono::steady_clock::now();
		const auto                              quests = CurrentQuests(a_player);
		const auto                              size = static_cast<int>(quests.size());
		const auto                              it = std::ranges::find(quests, a_player->activeQuest);
		const auto                              from = it != quests.end() ? static_cast<int>(it - quests.begin()) : (a_step > 0 ? -1 : size);
		RE::TESQuest*                           quest = nullptr;
		int                                     asked = 0;
		while (!quest && asked < size) {
			++asked;
			const auto candidate = quests[((from + asked * a_step) % size + size) % size];
			build(candidate, &hudScratch);
			quest = hudScratch.item ? candidate : nullptr;
		}
		const auto took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		if (!quest) {
			REX::INFO("key pressed; none of {} quests has a marker, {:.1f} ms", size, took);
			return;
		}

		static REL::Relocation<void(RE::PlayerCharacter*, const void*)>            setActive{ kSetActiveQuest };
		static REL::Relocation<bool(const char*, float, const void*, const void*)> showMessage{ kShowMessage };
		if (a_player->activeQuest != quest) {
			setActive(a_player, quest);
		}
		Objective::Remember(quest, LatestLogText(quest));
		Objective::tracked = Objective::Number(quest);
		if (const auto title = ReadAt<const char*>(quest, kQuestTitle); Settings::switchMessage && title && *title) {
			Message::Expect(title, Objective::tracked);
			showMessage(title, 2.0f, nullptr, nullptr);
		}
		const auto id = ReadAt<const char*>(quest, offsetof(RE::TESQuest, formEditorID));
		REX::INFO("key pressed; active quest is now {}, {} of {} quests asked in {:.1f} ms", id ? id : "?", asked, size, took);
	}

	void CheckKeys(RE::PlayerCharacter* a_player)
	{
		static bool nextWasDown = false;
		static bool previousWasDown = false;
		const auto  pressed = [](int a_key, bool& a_wasDown) {
			const bool down = a_key && (GetAsyncKeyState(a_key) & 0x8000) != 0;
			return !std::exchange(a_wasDown, down) && down;
		};
		const bool next = pressed(Settings::nextQuestKey, nextWasDown);
		const bool previous = pressed(Settings::previousQuestKey, previousWasDown);
		if ((!next && !previous) || !IsGameInFront()) {
			return;
		}
		constexpr int kPlaying = 1;
		const auto    ui = RE::InterfaceManager::GetInstance(false, true);
		const int     mode = ui ? ui->menuMode : 0;
		if (mode != kPlaying) {
			REX::INFO("quest key ignored in a menu (mode {})", mode);
			return;
		}
		SwitchQuest(a_player, next ? 1 : -1);
	}

	// The HUD asks for the active quest's targets to put them on the compass. It numbers the
	// markers in the list's order, leaving out targets that aren't anywhere, so leave those out
	// here, and note which quest each number stands for.
	std::chrono::steady_clock::duration gameTook{};  // Krinik: the game's own search in the last update, it runs without this mod too

	void* CollectHudTargets(RE::PlayerCharacter* a_player)
	{
		static REL::Relocation<GetTargets_t*> original{ kGetQuestTargets };
		if (a_player && Settings::compassOtherQuests) {
			RefreshHudQuests(a_player);
		}
		if (a_player && (Settings::nextQuestKey || Settings::previousQuestKey)) {
			CheckKeys(a_player);
		}
		const auto asked = std::chrono::steady_clock::now();
		const auto own = original(a_player);
		gameTook = std::chrono::steady_clock::now() - asked;
		// Krinik: with both settings off nobody reads the names and the list stays the game's own, so nothing is gathered.
		if (!a_player || (!Settings::compassNames && !Settings::compassOtherQuests)) {
			return own;
		}

		Compass::Shown           shown;
		std::vector<const void*> places;
		std::size_t              count = 0;
		hudCombined[0] = {};
		const auto add = [&](void* a_target, const RE::TESQuest* a_quest, bool a_tracked) {
			const auto place = count < kMaxTargets ? PlaceOf(a_target) : nullptr;
			// Of several quests in one place only one name fits; the tracked quest comes first.
			if (!place || (!a_tracked && std::ranges::find(places, place) != places.end())) {
				return;
			}
			places.push_back(place);
			hudCombined[count] = { a_target, nullptr };
			if (count) {
				hudCombined[count - 1].next = &hudCombined[count];
			}
			++count;
			shown.titles.push_back(TitleOf(a_quest));
			shown.tracked += a_tracked ? 1 : 0;
		};
		for (auto node = static_cast<const Node*>(own); node && node->item; node = node->next) {
			add(node->item, a_player->activeQuest, true);
		}
		if (Settings::compassOtherQuests) {
			for (const auto& item : hudQuests) {
				if (item.quest != a_player->activeQuest) {
					for (const auto target : item.targets) {
						add(target, item.quest, false);
					}
				}
			}
		}
		Compass::Show(std::move(shown));
		return Settings::compassOtherQuests ? hudCombined : own;
	}

	// Krinik: what this costs the game, once a minute in the log. The game's own part is told apart: it is there without the mod.
	void* HudTargets(RE::PlayerCharacter* a_player)
	{
		using Clock = std::chrono::steady_clock;
		static Clock::duration sum{}, longest{}, game{};
		static int             calls = 0;
		static auto            since = Clock::now();
		const auto             start = Clock::now();
		const auto             list = CollectHudTargets(a_player);
		const auto             end = Clock::now();
		sum += end - start - gameTook;
		game += gameTook;
		longest = (std::max)(longest, end - start - gameTook);
		++calls;
		if (end - since >= std::chrono::minutes{ 1 }) {
			using Ms = std::chrono::duration<double, std::milli>;
			REX::INFO("cost: {} updates of the HUD in {:.0f} s, {:.3f} ms each, {:.3f} ms the longest, the game's own search {:.3f} ms each", calls, Ms(end - since).count() / 1000, Ms(sum).count() / calls,
				Ms(longest).count(), Ms(game).count() / calls);
			sum = longest = game = {};
			calls = 0;
			since = end;
		}
		return list;
	}

	// The local map looks up only targets in the same place as the player. For the others it goes
	// straight to the door, and several quests can share one door, so the door alone doesn't tell
	// which target is being drawn. The map draws them in order though, so keep our place in the list.
	void* LocalTarget(void* a_target, bool a_resolve)
	{
		static REL::Relocation<void*(void*, bool)> original{ kGetTargetRef };
		lookedUp = a_target;
		return original(a_target, a_resolve);
	}

	void* LocalPosition(void* a_object)
	{
		const auto target = std::exchange(lookedUp, nullptr);
		drawing = nullptr;
		for (auto node = upcoming; node && node->item; node = node->next) {
			if (target ? node->item == target : ReadAt<const void*>(node->item, kTargetDoor) == a_object) {
				drawing = node->item;
				upcoming = node->next;
				break;
			}
		}
		const auto functions = *static_cast<const std::byte* const*>(a_object);
		return ReadAt<void* (*)(void*)>(functions, kPositionFunction)(a_object);
	}

	// A quest's newest journal entry. The game puts new entries first; go by date in case that changes.
	std::string LatestLogText(RE::TESQuest* a_quest)
	{
		const auto player = RE::PlayerCharacter::GetSingleton();
		void*      latest = nullptr;
		int        latestDate = -1;
		std::size_t entries = 0;
		for (auto node = player ? reinterpret_cast<const Node*>(&player->listQuestLog) : nullptr; node && entries < kMaxLog; node = node->next, ++entries) {
			if (!node->item || ReadAt<RE::TESQuest*>(node->item, kStageItemQuest) != a_quest) {
				continue;
			}
			if (const auto when = ReadAt<const std::uint16_t*>(node->item, kStageItemDate)) {
				const auto date = when[1] * 1000 + when[0];
				if (date > latestDate) {
					latest = node->item;
					latestDate = date;
				}
			}
		}
		static REL::Relocation<const char*(void*, RE::TESQuest*)> getText{ kGetLogText };
		const auto text = latest ? getText(latest, a_quest) : nullptr;
		return text ? text : "";
	}

	void Label(MapIcon* a_icon)
	{
		const auto it = questOf.find(std::exchange(drawing, nullptr));
		if (!a_icon || it == questOf.end() || a_icon->type != kQuestIcon || a_icon->name[2] != 0 || a_icon->name[3] != 15) {
			return;
		}
		const auto title = ReadAt<const char*>(it->second, kQuestTitle);
		if (!title || !*title) {
			return;
		}
		// Let the game allocate the text, since the game frees it.
		static REL::Relocation<void(void*, const char*, std::size_t)> construct{ kConstructString };
		std::memset(a_icon->name, 0, sizeof(a_icon->name));
		construct(a_icon->name, title, std::strlen(title));
		const std::scoped_lock lock{ titlesLock };
		titles.emplace(title, title + std::strlen(title));
		// Quest icons don't use the rotation, so it can carry which quest this is.
		a_icon->rotation = Objective::Remember(it->second, LatestLogText(it->second));
		a_icon->hoverable = true;
		a_icon->fastTravelEnabled = false;
	}

	void* AddIcon(void* a_where, MapIcon* a_icon)
	{
		static REL::Relocation<void*(void*, MapIcon*)> original{ kAddIcon };
		Label(a_icon);
		return original(a_where, a_icon);
	}

	void* GrowIcons(void* a_list, void* a_where, MapIcon* a_icon)
	{
		static REL::Relocation<void*(void*, void*, MapIcon*)> original{ kGrowIcons };
		Label(a_icon);
		return original(a_list, a_where, a_icon);
	}

	// The interface names each icon widget after its label. Quest icons normally have none, so
	// they get unique names; keep it that way, or two targets of one quest would share a widget.
	void* IconKey(void* a_name, const wchar_t* a_text, std::int32_t a_type)
	{
		static REL::Relocation<void*(void*, const wchar_t*, std::int32_t)> original{ kMakeName };
		bool ours = false;
		if (a_text && *a_text) {
			const std::scoped_lock lock{ titlesLock };
			ours = titles.contains(std::wstring_view{ a_text });
		}
		if (ours) {
			Hover::Install();  // runs on the interface's side, just before the widgets are made
		}
		return original(a_name, ours ? L"" : a_text, a_type);
	}

	// Interface side: note which map screen the icons are for, so a click can be sent through it.
	void* ViewModel(void* a_holder)
	{
		static REL::Relocation<void*(void*)> original{ kGetViewModel };
		const auto                           screen = original(a_holder);
		Hover::mapScreen = static_cast<UE::UObject*>(screen);
		return screen;
	}

	// Game side: a quest was clicked, in the journal or on one of our markers.
	void ClickRow(void* a_menu, std::uint32_t a_row)
	{
		static REL::Relocation<void(void*, std::uint32_t)> original{ kClickRow };
		const auto                                         number = static_cast<std::int64_t>(a_row) + 1 - Hover::kClickedQuest;  // the caller took one off
		if (number <= 0 || number > 0xFFFF) {
			original(a_menu, a_row);
			return;
		}

		static REL::Relocation<void(RE::PlayerCharacter*, const void*)> setActive{ kSetActiveQuest };
		static REL::Relocation<void(void*)>                             updatePanel{ kUpdateQuestPanel };
		const auto                                                      player = RE::PlayerCharacter::GetSingleton();
		if (number == Hover::kStopTracking) {
			if (player && player->activeQuest) {
				setActive(player, nullptr);
			}
			REX::INFO("no quest is active now");
			return;
		}
		const auto quest = Objective::Quest(static_cast<std::int32_t>(number));
		bool        current = false;
		std::size_t entries = 0;
		for (auto node = player && quest ? reinterpret_cast<const Node*>(&player->listQuestLog) : nullptr; node && !current && entries < kMaxLog; node = node->next, ++entries) {
			current = node->item && ReadAt<const void*>(node->item, kStageItemQuest) == quest;
		}
		if (!current || (ReadAt<std::uint8_t>(quest, kQuestFlags) & kQuestCompleted)) {
			REX::ERROR("the clicked marker's quest isn't a current one; nothing changed");
			return;
		}
		if (player->activeQuest != quest) {
			setActive(player, quest);
			updatePanel(a_menu);
		}
		const auto id = ReadAt<const char*>(quest, offsetof(RE::TESQuest, formEditorID));
		REX::INFO("active quest is now {}", id ? id : "?");
	}

	// Patch a call only if it's exactly the call we expect.
	bool IsExpectedCall(std::uintptr_t a_site, REL::ID a_target)
	{
		const auto site = reinterpret_cast<const std::uint8_t*>(a_site);
		return site[0] == 0xE8 && a_site + 5 + *reinterpret_cast<const std::int32_t*>(site + 1) == a_target.address();
	}
}

namespace
{
	void InstallCompass()
	{
		REL::Relocation<std::uintptr_t> hud{ Compass::kUpdateHud, Compass::kHudTargetsCall };
		REL::Relocation<std::uintptr_t> set{ Compass::kSetMarkers, Compass::kSetMarkersCall };
		REL::Relocation<std::uintptr_t> setAsync{ Compass::kSetMarkersAsync, Compass::kSetMarkersAsyncCall };
		if (!IsExpectedCall(hud.address(), kGetQuestTargets) || !IsExpectedCall(set.address(), Compass::kConvertMarkers) || !IsExpectedCall(setAsync.address(), Compass::kConvertMarkers)) {
			REX::ERROR("compass code differs; it will show distances without quest names");
			return;
		}
		REL::Relocation<std::uintptr_t> prepare{ Compass::kReceiveMarkers, Compass::kPrepareCall };
		if (!IsExpectedCall(prepare.address(), Compass::kPrepare)) {
			REX::ERROR("compass code differs; other quests won't be shown on it");
			Settings::compassOtherQuests = false;
		} else if (Settings::compassOtherQuests) {
			prepare.write_call<5>(Compass::Prepare);
		}
		hud.write_call<5>(HudTargets);
		set.write_call<5>(Compass::ConvertMarkers);
		setAsync.write_call<5>(Compass::ConvertMarkers);
		REX::INFO("compass quest names installed");
	}
}

namespace
{
	void InstallMessages()
	{
		if (!Settings::switchMessage || (!Settings::nextQuestKey && !Settings::previousQuestKey)) {
			return;
		}
		REL::Relocation<std::uintptr_t> add{ Message::kReceive, Message::kAddCall };
		REL::Relocation<std::uintptr_t> timer{ Message::kStartTime, Message::kSetTimerCall };
		if (!IsExpectedCall(add.address(), Message::kAdd) || !IsExpectedCall(timer.address(), Message::kSetTimer)) {
			REX::ERROR("message code differs; quest switches show one after another, without the objective");
			return;
		}
		add.write_call<5>(Message::Add);
		timer.write_call<5>(Message::SetTimer);
		REX::INFO("quest switch messages installed");
	}

	void InstallClicks()
	{
		if (!Settings::clickToTrack) {
			return;
		}
		REL::Relocation<std::uintptr_t> row{ kQuestClicked, kClickRowCall };
		REL::Relocation<std::uintptr_t> screen{ kReceiveIcons, kViewModelCall };
		if (!IsExpectedCall(row.address(), kClickRow) || !IsExpectedCall(screen.address(), kGetViewModel)) {
			REX::ERROR("quest click code differs; markers can't be clicked");
			return;
		}
		row.write_call<5>(ClickRow);
		screen.write_call<5>(ViewModel);
		Hover::clickable = true;
		REX::INFO("marker clicks installed");
	}
}

OBSE_PLUGIN_LOAD(const OBSE::LoadInterface* a_obse)
{
	OBSE::Init(a_obse, { .trampoline = true, .trampolineSize = 512 });

	Settings::Load();
	InstallCompass();
	InstallMessages();

	REL::Relocation<std::uintptr_t> world{ kRefreshWorldMap, kWorldMapCall };
	REL::Relocation<std::uintptr_t> local{ kRefreshLocalMap, kLocalMapCall };
	if (!IsExpectedCall(world.address(), kGetQuestTargets) || !IsExpectedCall(local.address(), kGetQuestTargets)) {
		REX::ERROR("the map code isn't what this plugin was made for; nothing changed");
		return true;
	}
	world.write_call<5>(WorldMapTargets);
	local.write_call<5>(LocalMapTargets);
	REX::INFO("map hooks installed");

	REL::Relocation<std::uintptr_t> target{ kRefreshWorldMap, kTargetRefCall };
	REL::Relocation<std::uintptr_t> add{ kRefreshWorldMap, kAddIconCall };
	REL::Relocation<std::uintptr_t> grow{ kRefreshWorldMap, kGrowIconsCall };
	REL::Relocation<std::uintptr_t> key{ kReceiveIcons, kIconKeyCall };
	if (!IsExpectedCall(key.address(), kMakeName) || !IsExpectedCall(target.address(), kGetTargetRef) || !IsExpectedCall(add.address(), kAddIcon) || !IsExpectedCall(grow.address(), kGrowIcons)) {
		REX::ERROR("icon code differs; markers will show without titles");
		return true;
	}
	key.write_call<5>(IconKey);
	target.write_call<5>(DrawingTarget);
	add.write_call<5>(AddIcon);
	grow.write_call<5>(GrowIcons);
	REX::INFO("hover titles installed");
	InstallClicks();

	REL::Relocation<std::uintptr_t> localTarget{ kRefreshLocalMap, kLocalTargetRefCall };
	REL::Relocation<std::uintptr_t> localPosition{ kRefreshLocalMap, kLocalPositionCall };
	REL::Relocation<std::uintptr_t> localAdd{ kRefreshLocalMap, kLocalAddIconCall };
	REL::Relocation<std::uintptr_t> localGrow{ kRefreshLocalMap, kLocalGrowIconsCall };
	constexpr std::array<std::uint8_t, 6> positionCall{ 0xFF, 0x92, 0x18, 0x03, 0x00, 0x00 };  // call [rdx+318h]
	if (!IsExpectedCall(localTarget.address(), kGetTargetRef) || std::memcmp(reinterpret_cast<const void*>(localPosition.address()), positionCall.data(), positionCall.size()) != 0 || !IsExpectedCall(localAdd.address(), kAddIcon) || !IsExpectedCall(localGrow.address(), kGrowIcons)) {
		REX::ERROR("local map code differs; its markers will show without titles");
		return true;
	}
	localTarget.write_call<5>(LocalTarget);
	localPosition.write_call<6>(LocalPosition);
	localAdd.write_call<5>(AddIcon);
	localGrow.write_call<5>(GrowIcons);
	REX::INFO("local map hover titles installed");
	return true;
}
