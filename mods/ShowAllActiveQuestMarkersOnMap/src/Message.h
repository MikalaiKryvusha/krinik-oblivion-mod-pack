#pragma once

// The message that says which quest a key press switched to.
//
// The game shows its messages one after another, each for a few seconds, so switching quickly
// would leave a long line of them. This lets a new message of ours take the place of the last
// one, on screen or still waiting, and adds the quest's objective. The game's own messages keep
// their place and their time.

#include "UE/F/FText.h"
#include "UE/T/TArray.h"

#include "Objective.h"
#include "Settings.h"

namespace Message
{
	// Game version 1.512.105 (Address Library IDs)
	constexpr REL::ID     kReceive{ 304281 };  // interface side, on its main thread
	constexpr std::size_t kAddCall = 0x176;
	constexpr REL::ID     kAdd{ 309753 };       // put a message in the queue
	constexpr REL::ID     kPresent{ 310623 };   // put a message on the screen
	constexpr REL::ID     kStartTime{ 309931 };  // start the time a message stays
	constexpr std::size_t kSetTimerCall = 0xE8;
	constexpr REL::ID     kSetTimer{ 241821 };
	constexpr std::size_t kQueue = 0x140;  // in the messages' view model; the first is on screen
	constexpr std::size_t kTimeOver = 0x151;
	constexpr std::size_t kTimerOwner = 0x48;  // in the timer's callback: the view model

	constexpr float kSeconds = 3.5009765625f;  // how long ours stay; an odd number, to know them by

	struct Notice  // FLegacyNotificationProperties
	{
		UE::FText text;     // 00
		float     seconds;  // 18
		void*     icon;     // 20
		bool      isQuest;  // 28
	};
	static_assert(sizeof(Notice) == 0x30);

	struct Expected
	{
		std::string title;  // a key or text
		int         quest;
	};
	inline std::mutex            lock;
	inline std::deque<Expected> expected;

	// Game side, just before sending the quest's title as a message.
	inline void Expect(std::string a_title, int a_quest)
	{
		const std::scoped_lock guard{ lock };
		expected.push_back({ std::move(a_title), a_quest });
		if (expected.size() > 16) {
			expected.pop_front();
		}
	}

	inline std::wstring ToString(const UE::FText& a_text)
	{
		const auto& string = a_text.ToString();
		const auto  data = UE::GetData(string);
		return data && UE::GetNum(string) > 1 ? std::wstring{ data } : std::wstring{};
	}

	// The quest a message is about, if we sent it, or 0.
	inline int QuestOf(const std::wstring& a_text)
	{
		const std::scoped_lock guard{ lock };
		for (auto it = expected.begin(); it != expected.end(); ++it) {
			if (Objective::Translate(it->title) == a_text) {
				const auto quest = it->quest;
				expected.erase(expected.begin(), it + 1);
				return quest;
			}
		}
		return 0;
	}

	// The message box breaks lines by itself, but not always at the same width. Break them here
	// instead, the same as on the map, and keep the box from doing it: it can't at these spaces.
	inline std::wstring Lines(const std::wstring& a_objective)
	{
		auto text = Objective::Wrap(a_objective);
		std::ranges::replace(text, L' ', L'\xA0');
		return text;
	}

	inline void Replace(UE::FText& a_text, const UE::FText& a_with)
	{
		std::destroy_at(&a_text);
		std::construct_at(&a_text, a_with);
	}

	inline void Add(std::byte* a_messages, Notice* a_notice)
	{
		static REL::Relocation<void(void*, Notice*)> original{ kAdd };
		static REL::Relocation<void(void*, Notice*)> present{ kPresent };
		const auto                                   title = ToString(a_notice->text);
		const auto                                   quest = title.empty() ? 0 : QuestOf(title);
		if (!quest) {
			original(a_messages, a_notice);
			return;
		}

		const auto objective = Settings::switchObjective ? Objective::Text(static_cast<float>(quest)) : std::wstring{};
		if (!objective.empty()) {
			Replace(a_notice->text, UE::FText::FromString(UE::FString{ (title + L"\n" + Lines(objective)).c_str() }));
		}
		a_notice->seconds = kSeconds;

		static bool logged = false;
		if (!std::exchange(logged, true)) {
			REX::INFO("message: a quest switch, objective {} characters", objective.size());
		}

		auto& queue = *reinterpret_cast<UE::TArray<Notice>*>(a_messages + kQueue);
		for (std::int32_t i = 0; i < queue.Num(); ++i) {
			if (queue[i].seconds == kSeconds) {
				Replace(queue[i].text, a_notice->text);
				if (i == 0) {
					a_messages[kTimeOver] = std::byte{ 1 };  // so the time can start again
					present(a_messages, &queue[0]);
				}
				return;
			}
		}
		original(a_messages, a_notice);
	}

	// The game forgets the timer it starts here. Keep it, so that starting the time again stops
	// the one that's still running; the timer function does that by itself.
	inline void SetTimer(void* a_timers, std::uint64_t*, std::byte* a_callback, float a_seconds, bool a_loop, float a_first)
	{
		static REL::Relocation<void(void*, std::uint64_t*, std::byte*, float, bool, float)> original{ kSetTimer };
		static std::unordered_map<const void*, std::uint64_t>                               timers;  // by view model
		original(a_timers, &timers[*reinterpret_cast<const void* const*>(a_callback + kTimerOwner)], a_callback, a_seconds, a_loop, a_first);
	}
}
