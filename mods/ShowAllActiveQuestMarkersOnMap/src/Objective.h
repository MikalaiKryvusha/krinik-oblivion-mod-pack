#pragma once

// What to do next in each quest, for the labels: a short objective written for the newest journal
// entry or, for quests we don't know, the end of the entry itself. The game side stores the
// entry, the interface side reads it.
//
// Krinik, 23 December 2026: the short objectives are English. In a Russian game the end of the
// entry stands there for every quest, and its last sentence is never cut. [NOT-TESTED in the game]

#include "UE/F/FText.h"

#include "ShortObjectives.h"

namespace Objective
{
	constexpr REL::ID     kTranslate{ 308066 };  // std::string (key or text) -> FText, as every menu does it
	constexpr std::size_t kMaxLength = 140;
	constexpr std::size_t kMaxSentence = 240;  // Krinik: the longest last sentence of a Russian entry has 232 letters
	constexpr std::size_t kLineLength = 64;  // nearly every objective fits on one line

	inline std::mutex                           lock;
	inline std::unordered_map<const void*, int> numbers;  // quest -> its number, for as long as the game runs
	inline std::vector<std::string>             entries;  // journal text by quest number
	inline std::vector<const void*>             quests;   // quest by its number

	inline std::atomic<int> tracked{ 0 };  // the active quest's number, or 0

	// Call with the lock held.
	inline int NumberLocked(const void* a_quest)
	{
		const auto number = numbers.try_emplace(a_quest, static_cast<int>(numbers.size()) + 1).first->second;
		const auto size = (std::max)(entries.size(), static_cast<std::size_t>(number) + 1);
		entries.resize(size);
		quests.resize(size);
		quests[number] = a_quest;
		return number;
	}

	inline int Number(const void* a_quest)
	{
		const std::scoped_lock guard{ lock };
		return a_quest ? NumberLocked(a_quest) : 0;
	}

	inline float Remember(const void* a_quest, std::string a_text)
	{
		const std::scoped_lock guard{ lock };
		const auto             number = NumberLocked(a_quest);
		entries[number] = std::move(a_text);
		return static_cast<float>(number);
	}

	inline const void* Quest(std::int32_t a_number)
	{
		const std::scoped_lock guard{ lock };
		return a_number > 0 && static_cast<std::size_t>(a_number) < quests.size() ? quests[a_number] : nullptr;
	}

	inline std::wstring Translate(const std::string& a_text)
	{
		static REL::Relocation<void*(UE::FText*, const std::string*)> translate{ kTranslate };

		UE::FText text;
		translate(&text, &a_text);
		const auto& string = text.ToString();
		const auto  data = UE::GetData(string);
		return data && UE::GetNum(string) > 1 ? std::wstring{ data } : std::wstring{};
	}

	// Journal entries tell what happened, then what to do: keep whole sentences from the end.
	inline std::wstring Shorten(const std::wstring& a_text)
	{
		std::wstring text;
		for (const auto c : a_text) {
			const bool space = c == L' ' || c == L'\n' || c == L'\r' || c == L'\t' || c == L'\xA0';
			if (!space) {
				text += c;
			} else if (!text.empty() && text.back() != L' ') {
				text += L' ';
			}
		}
		while (!text.empty() && text.back() == L' ') {
			text.pop_back();
		}
		if (text.size() <= kMaxLength) {
			return text;
		}

		for (auto i = text.size() - kMaxLength; i + 2 < text.size(); ++i) {
			if ((text[i] == L'.' || text[i] == L'!' || text[i] == L'?') && text[i + 1] == L' ') {
				return text.substr(i + 2);
			}
		}
		// Krinik: the last sentence whole, also when it is longer than the limit above.
		auto last = text.size() - 1;
		while (last > 1 && !(text[last - 1] == L' ' && (text[last - 2] == L'.' || text[last - 2] == L'!' || text[last - 2] == L'?'))) {
			--last;
		}
		last = last > 1 ? last : 0;
		if (text.size() - last <= kMaxSentence) {
			return text.substr(last);
		}
		auto start = text.size() - kMaxLength;  // one very long sentence
		start = text.find(L' ', start);
		return L"\x2026" + text.substr(start == std::wstring::npos ? text.size() - kMaxLength : start + 1);
	}

	// Fill each line before starting the next.
	inline std::wstring Wrap(const std::wstring& a_text)
	{
		std::wstring result;
		std::size_t  column = 0;
		for (std::size_t i = 0; i < a_text.size();) {
			const auto end = (std::min)(a_text.find(L' ', i), a_text.size());
			const auto length = end - i;
			if (column && column + 1 + length > kLineLength) {
				result += L'\n';
				column = 0;
			} else if (column) {
				result += L' ';
				++column;
			}
			result.append(a_text, i, length);
			column += length;
			i = end + 1;
		}
		return result;
	}

	// Krinik: does the game speak Russian? The journal itself tells it.
	inline bool IsRussian(const std::wstring& a_text)
	{
		return std::ranges::any_of(a_text, [](wchar_t a_letter) { return a_letter >= 0x0400 && a_letter <= 0x04FF; });
	}

	inline const Short* Find(std::string_view a_key)
	{
		static const auto table = [] {
			std::unordered_map<std::string_view, const Short*> result;
			for (const auto& item : kShort) {
				result.emplace(item.key, &item);
			}
			return result;
		}();
		const auto it = table.find(a_key);
		return it != table.end() ? it->second : nullptr;
	}

	inline const Short* FindByText(const std::wstring& a_text)
	{
		static const auto table = [] {
			std::unordered_map<std::uint64_t, const Short*> result;
			for (const auto& item : kShort) {
				if (item.textHash) {
					result.emplace(item.textHash, &item);
				}
			}
			return result;
		}();
		std::uint64_t hash = 0xcbf29ce484222325;
		for (const auto c : a_text) {
			if ((c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z')) {
				hash = (hash ^ static_cast<std::uint64_t>(c)) * 0x100000001b3;
			}
		}
		const auto it = table.find(hash);
		return it != table.end() ? it->second : nullptr;
	}

	inline std::string_view Trim(std::string_view a_text)
	{
		constexpr std::string_view space{ " \t\r\n" };
		const auto                 first = a_text.find_first_not_of(space);
		return first == std::string_view::npos ? std::string_view{} : a_text.substr(first, a_text.find_last_not_of(space) - first + 1);
	}

	// The objective of the quest with this number, on one line; empty if there's nothing to show.
	inline std::wstring Text(float a_number)
	{
		std::string entry;
		{
			const std::scoped_lock guard{ lock };
			if (a_number >= 1.0f && a_number < static_cast<float>(entries.size())) {
				entry = entries[static_cast<std::size_t>(a_number)];
			}
		}
		if (entry.empty()) {
			return {};
		}

		// The first few entries go in the log, to show which way they were found.
		static std::set<std::string> logged;
		const auto                   log = [&](const char* a_how) {
			if (logged.size() < 20 && logged.insert(entry).second) {
				REX::INFO("journal entry {}: \"{}\"", a_how, entry.substr(0, 80));
			}
		};

		auto         known = Find(Trim(entry));
		std::wstring text = Translate(entry);
		if (IsRussian(text)) {
			log("is Russian, its end is shown");
			return known && known->objective.empty() ? std::wstring{} : Shorten(text);  // empty: the title is enough
		}
		if (!known) {
			known = FindByText(text);
			log(known ? "found by its text" : "has no short objective");
		} else {
			log("found by its key");
		}
		if (known) {
			return std::wstring(known->objective.begin(), known->objective.end());
		}
		return text.starts_with(L"LOC_") || text.starts_with(L"[NL]") ? std::wstring{} : Shorten(text);
	}
}
