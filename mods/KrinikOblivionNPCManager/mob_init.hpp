#pragma once
// Isolated preparation only. A campaign owns its decisions and immutable
// compiler output. No TES object, engine callbacks or registry entries here.
#include "encounter.hpp"
#include <algorithm>
#include <array>

namespace komp {
struct Effect {
    unsigned code, magnitude, area, duration, range, parameter;
};
struct Spell {
    FormID id;
    unsigned kind;
    std::vector<Effect> effects;
    FormID script;
};
struct Item {
    FormID id;
    unsigned count, type, soul, capacity;
    FormID script; // zero only for an explicitly scriptless leaf
    std::vector<Effect> effects; // never apply carried item effects to the actor
    FormID enchantment;
    unsigned charge, durability, weaponKind, armorRating, ammoScore;
    unsigned level{}; // its own, thrown at birth. 0: given directly, without steps
};
struct Package { FormID id; unsigned location, target, radius; };
struct Faction { FormID id; int rank; };
struct Traits {
    FormID style, script;
    unsigned flags, soul, reach;
    std::array<unsigned,8> attributes;
    std::array<unsigned,12> behavior;
    std::vector<Package> packages;
    std::vector<Faction> factions;
};
struct Resources { UID health, magicka, fatigue; };
struct MobInit {
    Ticket ticket;
    std::size_t ordinal;
    unsigned parent;
    Member life;
    Traits traits;
    Resources maximum, current;
    unsigned combat, magic, stealth, attack;
    unsigned armor{}, frostResistance{}, diseaseResistance{}, poisonResistance{};
    unsigned magicResistance{}, fireWeakness{};
    unsigned paralysisResistance{}, normalWeaponsResistance{};
    unsigned poisonWeakness{}, shockResistance{}, restoreHealth{}, chameleon{};
    bool waterBreathing{}, waterWalking{};
    std::vector<Item> inventory{}, death{};
    std::vector<std::size_t> equipment{}; // references into inventory, never duplicate items
    std::vector<Spell> spells{};
    std::vector<Effect> abilities{};
};

namespace birth {
struct Slot { FormID id; unsigned count; };
struct Choice { unsigned minimum; Slot value; };
struct Table {
    unsigned none;
    bool allBelow;
    std::vector<Choice> choices;
    bool useMagicSkill{}; // single-school tiered LVSP, checked by the compiler
};
struct Profile {
    Traits traits;
    unsigned anchor;
    bool automatic;
    Resources base;
    unsigned combat, magic, stealth, attack;
    std::vector<Slot> items, spells, death;
};
// Trusted input only from the offline compiler for the exact load order.
// The compiler admits repeated lists only with independent unit draws.
struct Catalogue {
    std::unordered_map<FormID,Profile> profiles;
    std::unordered_map<FormID,Table> lists;
    std::unordered_map<FormID,Item> items;
    std::unordered_map<FormID,Spell> spells;
};
// Linked once for the verified load order. No caller-supplied profiles.
const Catalogue& compiledProfiles();

// Contract identical to the level provider. A missing reply, including a
// throw, must be recoverable by campaign, life and draw index. Zero based.
struct Choices {
    virtual ~Choices() = default;
    virtual std::optional<unsigned> pick(UID campaign, UID uid,
        std::size_t index, unsigned bound) = 0;
};

using Group = std::vector<MobInit>;
struct Batch {
    Status status;
    std::shared_ptr<const Group> value{};
};

class Population {
    struct Draw { unsigned bound, value; };
    struct Entry {
        std::shared_ptr<const Decision> decision;
        std::shared_ptr<Group> group;
        std::vector<Draw> draws;
        Status status{Status::pending};
    };
    EncounterManager manager_;
    const Catalogue& data_;
    std::unordered_map<FormID,Entry> entries_;
    bool active_{};

    static MobInit stats(const Decision& d, std::size_t n, const Profile& p) {
        const auto m = d.members[n];
        const UID level = m.level, anchor = p.anchor;
        const Resources r{
            std::max<UID>(1,p.base.health*(2*level+3)/(2*anchor+3)),
            p.base.magicka*level/anchor,
            p.base.fatigue*(3*level+17)/(3*anchor+17)};
        const int delta = int(m.level) - (p.automatic ? 0 : int(anchor));
        auto skill = [delta](unsigned base) { return unsigned(std::max(0,int(base)+2*delta)); };
        // Provisional attack slope from the growth experiment. Combat is a
        // separate verification gate, including automatic roles.
        const unsigned attack = p.attack ? unsigned(std::max(1,int(p.attack)+delta)) : 0;
        return {d.ticket,n,d.parent,m,p.traits,r,r,skill(p.combat),skill(p.magic),
                skill(p.stealth),attack};
    }

    struct Refusal { Status reason; };
    // Only the pinned creature roles with one clear choice per slot.
    // Competing choices need native scoring. Reject instead of rerolling.
    static void outfit(MobInit& mob) {
        if (!(mob.traits.flags & 4)) return;
        std::optional<std::size_t> primary, shield, quiver;
        for (std::size_t i=0;i<mob.inventory.size();++i) {
            const auto& item = mob.inventory[i];
            if (item.type==0x50414557) { // WEAP
                if (primary || item.count!=1 || (item.weaponKind>3 && item.weaponKind!=5))
                    throw Refusal{Status::invalid};
                primary=i;
            } else if (item.type==0x4F4D4D41) { // AMMO
                if (!quiver || item.ammoScore>mob.inventory[*quiver].ammoScore) quiver=i;
            } else if (item.type==0x4F4D5241) { // ARMO: shields only in this catalogue
                if (shield || item.count!=1) throw Refusal{Status::invalid};
                shield=i;
            }
        }
        if (!primary) throw Refusal{Status::invalid};
        mob.equipment.push_back(*primary);
        if (mob.inventory[*primary].weaponKind==5) {
            if (!quiver) throw Refusal{Status::invalid};
            mob.equipment.push_back(*quiver);
            return;
        }
        if (shield && !(mob.inventory[*primary].weaponKind & 1)) {
            mob.equipment.push_back(*shield);
            mob.armor=mob.inventory[*shield].armorRating;
        }
    }

    void finish(Entry& e, Choices& choices) {
        const auto& d = *e.decision;
        while (e.group->size() < d.members.size()) {
            const auto n = e.group->size();
            const auto& profile = data_.profiles.at(d.members[n].species);
            auto mob = stats(d,n,profile);
            std::size_t next = 0;
            auto draw = [&](unsigned bound) {
                if (next == e.draws.size()) {
                    auto result = choices.pick(d.ticket.campaign,mob.life.uid,next,bound);
                    if (!result) throw Refusal{Status::pending};
                    e.draws.push_back({bound,*result});
                }
                const auto saved = e.draws[next++];
                if (saved.bound != bound || saved.value >= bound) throw Refusal{Status::invalid};
                return saved.value;
            };
            auto resolve = [&](auto&& self,Slot slot,unsigned level,bool nested,auto&& receive) -> void {
                const auto it = data_.lists.find(slot.id);
                if (it == data_.lists.end()) {
                    receive(slot);
                    return;
                }
                const auto& list = it->second;
                // The compiler verifies ascending order and the full
                // all-below tier span. Never discard equal weighted rows.
                const auto begin = list.choices.begin();
                unsigned tier = list.useMagicSkill ? mob.magic : level;
                // An open row gives something. Tables of the game send the
                // first step to a list that starts at level 3; an owner of
                // level 15 never got there, a weak item of his does.
                if (nested && begin!=list.choices.end()) tier=std::max(tier,begin->minimum);
                const auto end = std::upper_bound(begin,list.choices.end(),tier,
                    [](unsigned level,const Choice& c){ return level<c.minimum; });
                const auto first = list.allBelow || end==begin ? begin :
                    std::lower_bound(begin,end,(end-1)->minimum,
                        [](const Choice& c,unsigned level){ return c.minimum<level; });
                for (unsigned i=0;i<slot.count;++i) {
                    if (list.none && draw(100)<list.none) continue;
                    if (end!=first)
                        self(self,first[draw(static_cast<unsigned>(end-first))].value,level,true,receive);
                }
            };
            auto collect = [&](const std::vector<Slot>& slots, std::vector<Item>& out) {
                for (auto slot : slots) {
                    // One slot is one find, a bundle of arrows too. Its level
                    // holds through every nested list.
                    const unsigned level = data_.lists.contains(slot.id) ?
                        childLevel(mob.life.level,draw(100)) : 0;
                    resolve(resolve,slot,level,false,[&](Slot leaf) {
                        auto item = data_.items.at(leaf.id);
                        if (item.ammoScore) {
                            for (auto& old:out) {
                                if (old.id!=leaf.id) continue;
                                if (leaf.count>UINT32_MAX-old.count) throw Refusal{Status::overflow};
                                old.count+=leaf.count;
                                return;
                            }
                        }
                        item.count = leaf.count;
                        item.level = level;
                        out.push_back(std::move(item));
                    });
                }
            };
            collect(profile.items,mob.inventory);
            outfit(mob);
            for (auto slot : profile.spells) resolve(resolve,slot,mob.life.level,false,[&](Slot leaf) {
                auto& spell = data_.spells.at(leaf.id);
                mob.spells.push_back(spell);
                if (spell.kind == 4) {
                    for (auto effect : spell.effects) {
                        mob.abilities.push_back(effect);
                        switch (effect.code) {
                            case 0x52465352: mob.frostResistance += effect.magnitude; break; // RSFR
                            case 0x49445352: mob.diseaseResistance += effect.magnitude; break; // RSDI
                            case 0x4F505352: mob.poisonResistance += effect.magnitude; break; // RSPO
                            case 0x414D5352: mob.magicResistance += effect.magnitude; break; // RSMA
                            case 0x49464B57: mob.fireWeakness += effect.magnitude; break; // WKFI
                            case 0x52424157: mob.waterBreathing = true; break; // WABR
                            case 0x41574157: mob.waterWalking = true; break; // WAWA
                            case 0x41505352: mob.paralysisResistance += effect.magnitude; break; // RSPA
                            case 0x574E5352: mob.normalWeaponsResistance += effect.magnitude; break; // RSNW
                            case 0x4F504B57: mob.poisonWeakness += effect.magnitude; break; // WKPO
                            case 0x48535352: mob.shockResistance += effect.magnitude; break; // RSSH
                            case 0x45484552: mob.restoreHealth += effect.magnitude; break; // REHE
                            case 0x4C4D4843: mob.chameleon += effect.magnitude; break; // CHML
                            case 0x46464553: // SEFF script kept with its spell
                                if (!spell.script) throw Refusal{Status::invalid};
                                break;
                            default: throw Refusal{Status::invalid};
                        }
                    }
                }
            });
            collect(profile.death,mob.death);
            e.group->push_back(std::move(mob));
            e.draws.clear();
        }
    }

public:
    Population(UID campaign, std::size_t capacity)
        : manager_(campaign,capacity), data_(compiledProfiles()) {}
    Population(const Population&) = delete;
    Population& operator=(const Population&) = delete;

    Batch prepare(Ticket t, Event event, Provider& provider, Choices& choices) {
        if (active_) return {Status::busy};
        active_ = true;
        struct Guard { bool& active; ~Guard() { active=false; } } guard{active_};
        const auto decision = manager_.resolve(t,event,provider);
        if (decision.status != Status::ready) return {decision.status};
        auto it = entries_.find(t.point);
        if (it == entries_.end()) {
            if (event == Event::consume) return {Status::pending};
            const auto& members = decision.value->members;
            for (auto m : members) {
                if (!data_.profiles.contains(m.species)) {
                    entries_.emplace(t.point,Entry{decision.value,{},{},Status::invalid});
                    return {Status::invalid};
                }
            }
            auto group = std::make_shared<Group>();
            group->reserve(members.size());
            it = entries_.emplace(t.point,Entry{decision.value,std::move(group),{}}).first;
        }
        auto& e = it->second;
        if (e.decision != decision.value) return {Status::stale};
        if (e.status != Status::pending && e.status != Status::ready) return {e.status};
        if (e.status != Status::ready) {
            if (event == Event::consume) return {Status::pending};
            try {
                finish(e,choices);
                e.status = Status::ready;
            } catch (Refusal refusal) {
                e.status = refusal.reason;
                if (e.status != Status::pending) {
                    e.group.reset();
                    e.draws.clear();
                }
                return {e.status};
            }
        }
        return {Status::ready,e.group};
    }

    bool retire(Ticket t) {
        if (active_) return false;
        auto it = entries_.find(t.point);
        if (it == entries_.end() || it->second.status!=Status::ready
            || !manager_.retire(t)) return false;
        entries_.erase(it);
        return true;
    }
    // This is a confirmed reset of a rejected group, not normal retirement.
    // Selection may have succeeded before an unsupported profile was found.
    bool resetRefusal(Ticket t) {
        if (active_) return false;
        auto it=entries_.find(t.point);
        if (it==entries_.end()) return manager_.resetRefusal(t);
        const auto status=it->second.status;
        if ((status!=Status::invalid && status!=Status::overflow && status!=Status::capacity)
            || !manager_.retire(t)) return false;
        entries_.erase(it);
        return true;
    }
};
} // namespace birth
} // namespace komp
