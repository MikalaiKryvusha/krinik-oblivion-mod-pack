#pragma once

// Makes quest markers react to the mouse on the world map and the local map.
//
// Every map icon widget holds several layouts in a switcher. The hover button and the name
// label exist only in the layout for ordinary places; a quest marker shows another layout
// (just the triangle) and is closed to the mouse. Right after the map creates a quest icon,
// this moves that icon's own, otherwise unused, button and label onto the triangle.
// The map already listens for hovering on every icon, so nothing else is needed.
//
// Clicking a quest marker sends the message the journal sends when a quest is clicked there.
// It normally carries the quest's place in the journal's list; ours carries the quest's own
// number on top of kClickedQuest, and the game side (main.cpp) tells the two apart.
//
// The tracked quest's marker has a gold outline, and can be bigger. Where markers overlap, the label
// lists every quest there, and each click moves on to the next one.

#include "UE/F/FFrame.h"
#include "UE/F/FLegacyMapMenuIconProperties.h"
#include "UE/F/FLegacyMapMenuQuestProperties.h"
#include "UE/U/UClass.h"
#include "UE/U/UFunction.h"
#include "UE/U/UObject.h"
#include "UE/F/FStaticConstructObjectParameters.h"
#include "UE/F/FText.h"
#include "UE/U/UObjectGlobals.h"

#include "Objective.h"
#include "Settings.h"

namespace Hover
{
	// Engine layouts (UE 5.3)
	constexpr std::size_t kPropertyLink = 0x70;      // UStruct -> first property
	constexpr std::size_t kPropertyLinkNext = 0x48;  // FProperty
	constexpr std::size_t kPropertyName = 0x20;
	constexpr std::size_t kPropertySize = 0x34;
	constexpr std::size_t kPropertyOffset = 0x44;

	constexpr std::uint8_t kHitTestInvisible = 3;      // the mouse passes through this and everything inside
	constexpr std::uint8_t kSelfHitTestInvisible = 4;  // lets the mouse reach what's inside

	struct Layout  // FAnchorData
	{
		float  left, top, right, bottom;
		double minX, minY, maxX, maxY;
		double alignX, alignY;
	};
	static_assert(sizeof(Layout) == 0x40);

	struct CreatedParams  // OnIconCreated(icon, properties)
	{
		UE::UObject* icon;
		std::byte    data[sizeof(UE::FLegacyMapMenuIconProperties)];
	};
	static_assert(sizeof(CreatedParams) == 0x58);

	template <class T>
	T Read(const void* a_base, std::size_t a_offset)
	{
		return *reinterpret_cast<const T*>(static_cast<const std::byte*>(a_base) + a_offset);
	}

	inline const void* Property(const void* a_struct, const char* a_name)
	{
		const UE::FName name{ a_name };
		auto            property = Read<const void*>(a_struct, kPropertyLink);
		while (property && Read<UE::FName>(property, kPropertyName) != name) {
			property = Read<const void*>(property, kPropertyLinkNext);
		}
		return property;
	}

	// The address of a variable, only if it's exactly as big as we expect.
	inline std::byte* Variable(UE::UObject* a_object, const char* a_name, std::int32_t a_size)
	{
		const auto property = a_object ? Property(a_object->GetClass(), a_name) : nullptr;
		return property && Read<std::int32_t>(property, kPropertySize) == a_size ? reinterpret_cast<std::byte*>(a_object) + Read<std::int32_t>(property, kPropertyOffset) : nullptr;
	}

	// An object-type variable of a widget, by name.
	inline UE::UObject* Child(UE::UObject* a_object, const char* a_name)
	{
		const auto variable = Variable(a_object, a_name, 8);
		return variable ? Read<UE::UObject*>(variable, 0) : nullptr;
	}

	// A widget function, only if its parameters are exactly as big as we expect.
	inline UE::UFunction* Function(UE::UObject* a_object, const char* a_name, std::size_t a_size)
	{
		const auto function = a_object ? a_object->GetClass()->FindFunctionByName(UE::FName{ a_name }) : nullptr;
		return function && function->parmsSize == a_size ? function : nullptr;
	}

	struct AddChildParams
	{
		UE::UObject* content;
		UE::UObject* slot;
	};

	// Returns nullptr on success, or what was missing. Nothing is changed unless everything was found.
	inline const char* MakeHoverable(UE::UObject* a_icon)
	{
		const auto switcher = Child(a_icon, "icon_switcher");
		const auto triangle = Child(a_icon, "quest_icon_filling");
		const auto button = Child(a_icon, "icon_button");
		const auto label = Child(a_icon, "map_popup");
		if (!switcher || !triangle || !button || !label) {
			return "icon parts";
		}
		const auto triangleSlot = Child(triangle, "Slot");
		const auto labelSlot = Child(label, "Slot");
		const auto canvas = Child(triangleSlot, "Parent");
		if (!triangleSlot || !labelSlot || !canvas) {
			return "icon layout";
		}

		const auto getLayout = Function(triangleSlot, "GetLayout", sizeof(Layout));
		const auto setLayout = Function(triangleSlot, "SetLayout", sizeof(Layout));
		const auto getAutoSize = Function(triangleSlot, "GetAutoSize", 1);
		const auto setAutoSize = Function(triangleSlot, "SetAutoSize", 1);
		const auto addChild = Function(canvas, "AddChildToCanvas", sizeof(AddChildParams));
		const auto setVisibility = Function(switcher, "SetVisibility", 1);
		const auto getVisibility = Function(switcher, "GetVisibility", 1);
		if (!getLayout || !setLayout || !getAutoSize || !setAutoSize || !addChild || !setVisibility || !getVisibility) {
			return "interface functions";
		}
		if (labelSlot->GetClass() != triangleSlot->GetClass()) {
			return "label layout";
		}

		if (Child(labelSlot, "Parent") != canvas) {
			Layout buttonLayout{};
			Layout labelLayout{};
			bool   labelAutoSize = false;
			triangleSlot->ProcessEvent(getLayout, &buttonLayout);
			labelSlot->ProcessEvent(getLayout, &labelLayout);
			labelSlot->ProcessEvent(getAutoSize, &labelAutoSize);

			// The triangle's point touches the place it marks. Stop short of that,
			// so a town underneath can still be hovered and clicked.
			if (buttonLayout.minY == 0.0 && buttonLayout.maxY == 1.0) {
				buttonLayout.bottom += 12.0f;
			}
			AddChildParams buttonChild{ button, nullptr };
			canvas->ProcessEvent(addChild, &buttonChild);
			AddChildParams labelChild{ label, nullptr };
			canvas->ProcessEvent(addChild, &labelChild);
			if (!buttonChild.slot || !labelChild.slot) {
				return "new layout";
			}
			buttonChild.slot->ProcessEvent(setLayout, &buttonLayout);
			labelChild.slot->ProcessEvent(setLayout, &labelLayout);
			labelChild.slot->ProcessEvent(setAutoSize, &labelAutoSize);
		}

		// One closed layer is enough to keep the mouse out, so open every layer around the button.
		static bool logged = false;
		std::string layers;
		auto        widget = button;
		bool        reachedSwitcher = false;
		for (int depth = 0; widget && depth < 12; ++depth) {
			std::uint8_t visibility = 0;
			widget->ProcessEvent(getVisibility, &visibility);
			layers += std::format(" {}={}", depth, visibility);
			if (visibility == kHitTestInvisible) {
				visibility = kSelfHitTestInvisible;
				widget->ProcessEvent(setVisibility, &visibility);
				layers += ">4";
			}
			reachedSwitcher = reachedSwitcher || widget == switcher;
			widget = Child(Child(widget, "Slot"), "Parent");
			if (reachedSwitcher) {
				break;
			}
		}
		if (!logged) {
			logged = true;
			REX::INFO("layers around the hover button, inside out:{}", layers);
		}
		return reachedSwitcher ? nullptr : "a path from the button to the icon";
	}

	inline bool IsQuestIcon(UE::UObject* a_icon)
	{
		const auto slot = Child(Child(a_icon, "icon_button"), "Slot");
		const auto triangle = Child(Child(a_icon, "quest_icon_filling"), "Slot");
		return slot && triangle && Child(slot, "Parent") == Child(triangle, "Parent");
	}

	template <class T>
	bool Call(UE::UObject* a_object, const char* a_name, T a_params)
	{
		const auto function = Function(a_object, a_name, sizeof(T));
		if (function) {
			a_object->ProcessEvent(function, &a_params);
		}
		return function;
	}

	inline bool SetText(UE::UObject* a_widget, const std::wstring& a_text)
	{
		const auto function = Function(a_widget, "SetText", sizeof(UE::FText));
		if (function) {
			auto text = UE::FText::FromString(UE::FString{ a_text.c_str() });
			a_widget->ProcessEvent(function, &text);
		}
		return function;
	}

	// Make the objective's text smaller than the title it was copied from.
	inline void ShrinkFont(UE::UObject* a_text, float a_factor)
	{
		constexpr std::size_t kPropertiesSize = 0x58;  // UStruct
		constexpr std::size_t kStructOfProperty = 0x70;  // FStructProperty

		const auto font = Property(a_text->GetClass(), "Font");
		const auto type = font ? Read<const void*>(font, kStructOfProperty) : nullptr;
		if (!type || Read<std::int32_t>(type, kPropertiesSize) != Read<std::int32_t>(font, kPropertySize)) {
			return;
		}
		const auto size = Property(type, "Size");
		if (!size || Read<std::int32_t>(size, kPropertySize) != sizeof(float)) {
			return;
		}
		auto& value = *reinterpret_cast<float*>(reinterpret_cast<std::byte*>(a_text) + Read<std::int32_t>(font, kPropertyOffset) + Read<std::int32_t>(size, kPropertyOffset));
		if (value > 6.0f && value < 100.0f) {
			value *= a_factor;
		}
	}

	// The label holds one line of text in a frame. Put a column in the frame instead,
	// with that text at the top and a smaller copy of it, for the objective, underneath.
	inline UE::UObject* AddObjectiveText(UE::UObject* a_label)
	{
		const auto title = Child(a_label, "MapWorldIcontext");
		const auto frame = Child(Child(title, "Slot"), "Parent");
		const auto columnClass = UE::StaticFindObject<UE::UClass>(nullptr, nullptr, L"/Script/UMG.VerticalBox");
		if (!frame || !columnClass || !Function(title, "SetText", sizeof(UE::FText)) || !Function(frame, "SetContent", sizeof(AddChildParams))) {
			return nullptr;
		}

		UE::FStaticConstructObjectParameters columnParams{ columnClass };
		columnParams.outer = title->GetOuter();
		const auto column = UE::StaticConstructObject_Internal(columnParams);
		const auto addChild = Function(column, "AddChildToVerticalBox", sizeof(AddChildParams));
		if (!addChild) {
			return nullptr;
		}

		UE::FStaticConstructObjectParameters textParams{ title->GetClass() };
		textParams.outer = title->GetOuter();
		textParams.objectTemplate = title;
		const auto text = UE::StaticConstructObject_Internal(textParams);
		const auto textSlot = Variable(text, "Slot", 8);
		if (!textSlot) {
			return nullptr;
		}
		std::memset(textSlot, 0, 8);  // copied from the title; this one isn't placed anywhere yet
		ShrinkFont(text, 0.75f);

		Call(frame, "SetContent", AddChildParams{ column, nullptr });
		for (const auto child : { title, text }) {
			AddChildParams params{ child, nullptr };
			column->ProcessEvent(addChild, &params);
			Call(child, "SetJustification", std::uint8_t{ 0 });  // left
		}
		Call(Child(text, "Slot"), "SetPadding", std::array{ 0.0f, 4.0f, 0.0f, 0.0f });
		return text;
	}

	// The objective text below the title, if this label already has one.
	inline UE::UObject* FindObjectiveText(UE::UObject* a_label)
	{
		const auto title = Child(a_label, "MapWorldIcontext");
		const auto column = Child(Child(title, "Slot"), "Parent");
		const auto getCount = Function(column, "GetChildrenCount", sizeof(std::int32_t));
		struct
		{
			std::int32_t index{ 1 };
			UE::UObject* child{ nullptr };
		} params;
		const auto   getChild = Function(column, "GetChildAt", sizeof(params));
		std::int32_t count = 0;
		if (getCount && getChild) {
			column->ProcessEvent(getCount, &count);
			if (count == 2) {
				column->ProcessEvent(getChild, &params);
			}
		}
		return params.child;
	}

	struct Size  // FVector2D
	{
		double width{ 0.0 };
		double height{ 0.0 };
	};

	// How much of the label's background picture (T_map_icon_hover, 512x128) is the frame you
	// see. The rest is a soft shadow, mostly below it.
	constexpr double kFrameLeft = 36.0 / 512.0;
	constexpr double kFrameRight = 477.0 / 512.0;
	constexpr double kFrameTop = 12.0 / 128.0;
	constexpr double kFrameBottom = 68.0 / 128.0;

	// Size the picture so its visible frame fits around the text. Returns the picture's size,
	// or zero if nothing was changed.
	inline Size FitFrame(UE::UObject* a_text)
	{
		constexpr double kSpaceX = 20.0;
		constexpr double kSpaceTop = 10.0;
		constexpr double kSpaceBottom = 12.0;

		const auto column = Child(Child(a_text, "Slot"), "Parent");
		const auto frame = Child(Child(column, "Slot"), "Parent");
		const auto measure = Function(column, "ForceLayoutPrepass", 0);
		const auto getSize = Function(column, "GetDesiredSize", sizeof(Size));
		if (!measure || !getSize ||
			!Function(frame, "SetDesiredSizeScale", sizeof(Size)) || !Function(frame, "SetPadding", sizeof(float) * 4) ||
			!Function(frame, "SetHorizontalAlignment", 1) || !Function(frame, "SetVerticalAlignment", 1)) {
			return {};
		}

		Size text;
		column->ProcessEvent(measure, nullptr);
		column->ProcessEvent(getSize, &text);
		if (!(text.width > 1.0 && text.width < 3000.0 && text.height > 1.0 && text.height < 1000.0)) {
			return {};
		}

		const Size picture{
			(text.width + 2.0 * kSpaceX) / (kFrameRight - kFrameLeft),
			(text.height + kSpaceTop + kSpaceBottom) / (kFrameBottom - kFrameTop)
		};
		Call(frame, "SetDesiredSizeScale", Size{ 1.0, 1.0 });  // the game stretches it for a single line
		Call(frame, "SetHorizontalAlignment", std::uint8_t{ 1 });  // left
		Call(frame, "SetVerticalAlignment", std::uint8_t{ 1 });    // top
		Call(frame, "SetPadding", std::array{
									  static_cast<float>(picture.width * kFrameLeft + kSpaceX),
									  static_cast<float>(picture.height * kFrameTop + kSpaceTop),
									  static_cast<float>(picture.width * (1.0 - kFrameRight) + kSpaceX),
									  static_cast<float>(picture.height * (1.0 - kFrameBottom) + kSpaceBottom) });

		static bool logged = false;
		if (!logged) {
			logged = true;
			REX::INFO("label text {:.0f} x {:.0f}, frame picture {:.0f} x {:.0f}", text.width, text.height, picture.width, picture.height);
		}
		return picture;
	}

	inline const UE::FLegacyMapMenuIconProperties* Properties(UE::UObject* a_icon)
	{
		return reinterpret_cast<const UE::FLegacyMapMenuIconProperties*>(Variable(a_icon, "Properties", sizeof(UE::FLegacyMapMenuIconProperties)));
	}

	// The number of the quest an icon stands for, or 0.
	inline int QuestOf(UE::UObject* a_icon)
	{
		const auto properties = Properties(a_icon);
		return properties && properties->type == UE::ELegacyMapMenuIcon::Quest ? static_cast<int>(properties->playerRotation) : 0;
	}

	// Widgets of the same kind that share a widget's panel, itself included.
	inline std::vector<UE::UObject*> Siblings(UE::UObject* a_widget)
	{
		struct ChildParams
		{
			std::int32_t index{ 0 };
			UE::UObject* child{ nullptr };
		};
		std::vector<UE::UObject*> siblings;
		const auto                panel = Child(Child(a_widget, "Slot"), "Parent");
		const auto                getCount = Function(panel, "GetChildrenCount", sizeof(std::int32_t));
		const auto                getChild = Function(panel, "GetChildAt", sizeof(ChildParams));
		std::int32_t              count = 0;
		if (getCount && getChild) {
			panel->ProcessEvent(getCount, &count);
		}
		for (std::int32_t i = 0; i < count && i < 5000; ++i) {
			ChildParams params{ i };
			panel->ProcessEvent(getChild, &params);
			if (params.child && params.child->GetClass() == a_widget->GetClass()) {
				siblings.push_back(params.child);
			}
		}
		return siblings;
	}

	// Every quest icon on the same map as this one, itself included.
	inline std::vector<UE::UObject*> QuestIcons(UE::UObject* a_icon)
	{
		std::vector<UE::UObject*> icons;
		for (const auto icon : Siblings(a_icon)) {
			if (QuestOf(icon) > 0) {
				icons.push_back(icon);
			}
		}
		return icons;
	}

	struct Area  // on the screen
	{
		double x{ 0.0 };
		double y{ 0.0 };
		double width{ 0.0 };
		double height{ 0.0 };
	};

	// Where an icon's quest marker was last drawn; no width if that isn't known.
	inline Area AreaOf(UE::UObject* a_icon)
	{
		const auto widget = Child(Child(Child(a_icon, "quest_icon_filling"), "Slot"), "Parent");  // its box, which never grows
		const auto library = UE::StaticFindObject(nullptr, nullptr, L"/Script/UMG.Default__SlateBlueprintLibrary");
		const auto getGeometry = widget ? widget->GetClass()->FindFunctionByName(UE::FName{ "GetCachedGeometry" }) : nullptr;
		const auto size = getGeometry ? (static_cast<std::size_t>(getGeometry->parmsSize) + 7) / 8 * 8 : 0;  // of FGeometry
		const auto toScreen = Function(library, "LocalToAbsolute", size + 32);
		const auto getSize = Function(library, "GetAbsoluteSize", size + 16);
		if (size < 0x20 || size > 0x80 || !toScreen || !getSize) {
			static bool logged = false;
			if (!std::exchange(logged, true)) {
				REX::ERROR("can't tell where markers are on the screen; overlapping ones won't be listed");
			}
			return {};
		}
		alignas(16) std::byte params[0xC0]{};
		widget->ProcessEvent(getGeometry, params);
		library->ProcessEvent(getSize, params);
		Area area;
		area.width = Read<double>(params, size);
		area.height = Read<double>(params, size + 8);
		std::memset(params + size, 0, 32);
		library->ProcessEvent(toScreen, params);
		area.x = Read<double>(params, size + 16);
		area.y = Read<double>(params, size + 24);
		return area;
	}

	// The quests whose markers overlap this one, one icon for each: this one first, then the
	// others in a fixed order.
	inline std::vector<UE::UObject*> Overlapping(UE::UObject* a_icon)
	{
		constexpr double          kClose = 0.6;  // of a marker's size
		std::vector<UE::UObject*> result{ a_icon };
		const auto                here = Settings::overlappingMarkers ? AreaOf(a_icon) : Area{};
		if (!(here.width > 1.0 && here.height > 1.0)) {
			return result;
		}
		std::map<int, UE::UObject*> others;
		for (const auto icon : QuestIcons(a_icon)) {
			const auto quest = QuestOf(icon);
			if (icon == a_icon || quest == QuestOf(a_icon)) {
				continue;
			}
			const auto area = AreaOf(icon);
			if (area.width > 1.0 && std::abs(area.x - here.x) < here.width * kClose && std::abs(area.y - here.y) < here.height * kClose) {
				others.emplace(quest, icon);
			}
		}
		for (const auto& [quest, icon] : others) {
			result.push_back(icon);
		}
		return result;
	}

	inline std::wstring TitleOf(UE::UObject* a_icon)
	{
		const auto properties = Properties(a_icon);
		if (!properties) {
			return {};
		}
		const auto& title = properties->name.ToString();
		const auto  data = UE::GetData(title);
		return data && UE::GetNum(title) > 1 ? std::wstring{ data } : std::wstring{};
	}

	// Make the tracked quest's marker stand out.
	inline void Highlight(UE::UObject* a_icon)
	{
		using Color = std::array<float, 4>;
		constexpr Color kGold{ 1.0f, 0.62f, 0.12f, 1.0f };

		const auto quest = QuestOf(a_icon);
		const auto filling = Child(a_icon, "quest_icon_filling");
		if ((!Settings::goldOutline && Settings::trackedSize == 100) || !filling || quest <= 0) {
			return;
		}
		// The outline can't be found by name; it's the other picture next to the filling.
		UE::UObject* outline = nullptr;
		for (const auto picture : Siblings(filling)) {
			outline = picture != filling ? picture : outline;
		}
		const auto color = Variable(outline, "ColorAndOpacity", sizeof(Color));
		if (!color) {
			static bool logged = false;
			if (!std::exchange(logged, true)) {
				REX::ERROR("the tracked quest's marker can't be highlighted: {} not found", outline ? "its color was" : "the marker's outline was");
			}
			return;
		}
		static std::optional<Color> normal;  // from the first icon, before we've changed any
		if (!normal) {
			normal = Read<Color>(color, 0);
			REX::INFO("marker outline color is {} {} {} {}", (*normal)[0], (*normal)[1], (*normal)[2], (*normal)[3]);
		}

		const bool tracked = quest == Objective::tracked;
		const auto scale = tracked ? Settings::trackedSize / 100.0 : 1.0;
		for (const auto part : { outline, filling }) {
			Call(part, "SetRenderTransformPivot", Size{ 0.5, 1.0 });  // grow from the point, which marks the place
			Call(part, "SetRenderScale", Size{ scale, scale });
		}
		Call(outline, "SetColorAndOpacity", tracked && Settings::goldOutline ? kGold : *normal);
	}

	inline void ShowDetails(UE::UObject* a_icon)
	{
		const auto label = Child(a_icon, "map_popup");
		if (!label || !Properties(a_icon)) {
			return;
		}

		// Of overlapping quests, the tracked one goes first.
		auto here = Overlapping(a_icon);
		for (std::size_t i = 1; i < here.size(); ++i) {
			if (QuestOf(here[i]) == Objective::tracked) {
				std::swap(here[0], here[i]);
				break;
			}
		}
		const auto objectiveOf = [](UE::UObject* a_other) {
			return Settings::hoverObjectives ? Objective::Wrap(Objective::Text(static_cast<float>(QuestOf(a_other)))) : std::wstring{};
		};
		auto objective = objectiveOf(here[0]);
		if (here.size() > 1) {
			SetText(Child(label, "MapWorldIcontext"), TitleOf(here[0]));
			for (std::size_t i = 1; i < here.size(); ++i) {
				const auto other = objectiveOf(here[i]);
				objective += (objective.empty() ? L"+ " : L"\n+ ") + TitleOf(here[i]) + (other.empty() ? L"" : L"\n" + other);
			}
		}
		auto       text = FindObjectiveText(label);
		if (!text) {
			text = AddObjectiveText(label);
		}
		Size picture;
		if (text) {
			SetText(text, objective);
			Call(text, "SetVisibility", objective.empty() ? std::uint8_t{ 1 } : kSelfHitTestInvisible);  // 1: takes no space
			picture = FitFrame(text);
		}
		static bool logged = false;
		if (!logged) {
			logged = true;
			REX::INFO("objective text: {} characters, {}, {}", objective.size(), text ? "shown" : "not shown", picture.width > 0.0 ? "frame fitted" : "frame not fitted");
		}

		// The label places itself on top of the icon; move its visible frame beside the triangle,
		// tops level. Its position counts from the middle of the left edge of a box 46 wide and
		// high, with the triangle drawn 20 above it.
		if (const auto rightOfIcon = Variable(label, "IsIconOnLeft", 1)) {
			const auto x = Read<bool>(rightOfIcon, 0) ? 54.0 - picture.width * kFrameLeft : -8.0 + picture.width * (1.0 - kFrameRight);
			Call(Child(label, "Slot"), "SetPosition", std::array{ x, -43.0 - picture.height * kFrameTop });
		}
		Call(Child(a_icon, "Slot"), "SetZOrder", std::int32_t{ 50 });  // above other markers; the map restores it afterwards
	}

	// Two checkpoints for the log: did the mouse reach a marker, and was the map told to show its title?
	constexpr std::int32_t     kClickedQuest = 0x51000000;
	inline std::atomic<bool>   clickable{ false };    // the game side is ready for our clicks
	inline UE::UObject*        mapScreen{ nullptr };  // the map menu's view model, noted whenever icons arrive
	constexpr std::int32_t     kStopTracking = 0xFFFF;  // in place of a quest's number
	inline UE::FNativeFuncPtr  originalClicked{ nullptr };

	// The map shows the active quest in a panel. The game never takes that down while the map
	// is open, so do it from here.
	inline void HideQuestPanel()
	{
		using Panel = std::array<std::byte, sizeof(UE::FLegacyMapMenuQuestProperties)>;
		const auto current = Variable(mapScreen, "ActiveQuestData", sizeof(Panel));
		const auto set = Function(mapScreen, "SetActiveQuestData", sizeof(Panel));
		if (!current || !set) {
			REX::ERROR("the map's quest panel can't be hidden");
			return;
		}
		alignas(8) Panel panel = Read<Panel>(current, 0);  // the map screen makes its own copy
		panel[offsetof(UE::FLegacyMapMenuQuestProperties, isActive)] = std::byte{ 0 };
		mapScreen->ProcessEvent(set, &panel);
	}

	// What a click on this marker leads to: a quest's number, or 0 for none.
	inline int NextQuest(UE::UObject* a_icon)
	{
		const auto here = Overlapping(a_icon);
		const auto tracked = Objective::tracked.load();
		const auto it = std::ranges::find_if(here, [&](const auto a_other) { return QuestOf(a_other) == tracked; });
		if (it == here.end()) {
			return QuestOf(here.front());
		}
		if (it + 1 != here.end()) {
			return QuestOf(*(it + 1));
		}
		return Settings::clickAgainToStop ? 0 : QuestOf(here.front());
	}

	inline void OnClicked(UE::UObject* a_icon, UE::FFrame& a_stack, const void* a_result)
	{
		if (clickable && QuestOf(a_icon) > 0 && IsQuestIcon(a_icon)) {
			const auto quest = NextQuest(a_icon);
			if (Call(mapScreen, "RegisterSendClickedQuest", kClickedQuest + (quest ? quest : kStopTracking))) {
				REX::INFO("clicked a quest marker; tracking quest number {}", quest);
				Objective::tracked = quest;
				if (!quest) {
					HideQuestPanel();
				}
				for (const auto icon : QuestIcons(a_icon)) {
					Highlight(icon);
				}
				if (Settings::hoverLabels) {
					ShowDetails(a_icon);
				}
				return;
			}
			REX::ERROR("a quest marker was clicked, but the map screen can't send it");
		}
		originalClicked(a_icon, a_stack, a_result);
	}

	inline UE::FNativeFuncPtr originalEntered{ nullptr };
	inline UE::FNativeFuncPtr originalHovered{ nullptr };

	inline void OnMouseEntered(UE::UObject* a_icon, UE::FFrame& a_stack, const void* a_result)
	{
		static bool logged = false;
		if (!logged && IsQuestIcon(a_icon)) {
			logged = true;
			REX::INFO("the mouse reached a quest marker");
		}
		originalEntered(a_icon, a_stack, a_result);
	}

	inline void OnIconHovered(UE::UObject* a_map, UE::FFrame& a_stack, const void* a_result)
	{
		const auto icon = a_stack.locals ? *reinterpret_cast<UE::UObject* const*>(a_stack.locals) : nullptr;
		originalHovered(a_map, a_stack, a_result);
		if (!icon || !IsQuestIcon(icon)) {
			return;
		}
		if (!Settings::hoverLabels) {
			if (const auto hide = Function(icon, "HidePopup", 0)) {
				icon->ProcessEvent(hide, nullptr);
			}
			return;
		}
		ShowDetails(icon);

		static bool logged = false;
		if (!logged) {
			logged = true;
			const auto   label = Child(icon, "map_popup");
			const auto   getVisibility = Function(label, "GetVisibility", 1);
			std::uint8_t visibility = 255;
			if (getVisibility) {
				label->ProcessEvent(getVisibility, &visibility);
			}
			REX::INFO("the map was asked to show a quest title; label visibility is {}", visibility);
		}
	}

	inline void Watch(UE::UClass* a_class, const char* a_name, UE::FNativeFuncPtr a_hook, UE::FNativeFuncPtr& a_original)
	{
		const auto function = a_class->FindFunctionByName(UE::FName{ a_name });
		if (function && function->GetOuter() == a_class && function->func && function->func != a_hook) {
			a_original = function->func;
			function->func = a_hook;
		}
	}

	inline UE::FNativeFuncPtr originalCreated{ nullptr };

	inline void OnIconCreated(UE::UObject* a_map, UE::FFrame& a_stack, const void* a_result)
	{
		// Copy what we need first; the original consumes the call.
		UE::UObject* icon = nullptr;
		bool         wanted = false;
		if (a_stack.locals) {
			const auto params = reinterpret_cast<const CreatedParams*>(a_stack.locals);
			icon = params->icon;
			wanted = Read<std::uint8_t>(params->data, offsetof(UE::FLegacyMapMenuIconProperties, type)) == static_cast<std::uint8_t>(UE::ELegacyMapMenuIcon::Quest) &&
			         Read<bool>(params->data, offsetof(UE::FLegacyMapMenuIconProperties, isTargetable));
		}

		originalCreated(a_map, a_stack, a_result);

		if (icon && wanted) {
			Watch(icon->GetClass(), "BndEvt__WBP_LegacyMenu_MapIcon_icon_button_K2Node_ComponentBoundEvent_2_OnButtonHoverEvent__DelegateSignature", OnMouseEntered, originalEntered);
			Watch(icon->GetClass(), "BndEvt__WBP_LegacyMenu_MapIcon_icon_button_K2Node_ComponentBoundEvent_4_OnButtonClickedEvent__DelegateSignature", OnClicked, originalClicked);
			Watch(a_map->GetClass(), "OnIconHovered", OnIconHovered, originalHovered);
			Highlight(icon);
			const auto         missing = Settings::hoverLabels || Settings::clickToTrack ? MakeHoverable(icon) : nullptr;
			static const char* last = "";
			if (missing != last) {
				last = missing;
				if (missing) {
					REX::ERROR("quest icon can't be made hoverable, missing: {}", missing);
				} else {
					REX::INFO("quest icon made hoverable");
				}
			}
		}
	}

	// Called before quest icons are made; the widget may load late or be reloaded.
	inline void Install()
	{
		const auto map = UE::StaticFindObject<UE::UClass>(nullptr, nullptr, L"/Game/UI/Original/GameMenuLayer/Map/WBP_Modern_MapWidget.WBP_Modern_MapWidget_C");
		const auto created = map ? map->FindFunctionByName(UE::FName{ "OnIconCreated" }) : nullptr;

		static const char* last = "";
		const auto         say = [&](const char* a_text) {
			if (a_text != last) {
				last = a_text;
				REX::INFO("{}", a_text);
			}
		};
		if (!map || !created) {
			say(map ? "map screen has no OnIconCreated" : "map screen not loaded yet; will try again next time");
			return;
		}
		if (created->func == OnIconCreated) {
			return;
		}
		if (created->GetOuter() != map || created->parmsSize != sizeof(CreatedParams) || !created->func) {
			say("OnIconCreated differs; markers will show without titles");
			return;
		}
		originalCreated = created->func;
		created->func = OnIconCreated;
		say("watching for new map icons");
	}
}
