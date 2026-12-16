#pragma once
// Plan 140. New births in one TES session, on its owning thread only.
// An adapter must verify the live registries and ownership. This boundary
// does not make an early native registration safe or restore a saved game.
#include "numeric_init.hpp"

namespace komp::birth {

struct Attempt {
    UID campaign, life, number;
    bool operator==(const Attempt&) const = default;
};

enum class Outcome { unknown, absent, present };
struct Receipt {
    Attempt owner;
    Outcome outcome;
    FormID form;
};

struct Factory {
    virtual ~Factory() = default;
    // present: completed and owned in all registries. absent: no surviving
    // side effects and no late completion possible. Anything else is unknown.
    // References are borrowed for this call only. Never retain a TES pointer.
    virtual Receipt create(Attempt, const MobInit&, const NumericInit&) = 0;
    virtual Receipt recover(Attempt) = 0;
};

struct Delivery {
    Status status;
    FormID form{};
};

class BirthHandoff {
    struct SlotState {
        NumericInit numbers;
        UID attempt{};
        FormID form{};
        bool uncertain{};
    };
    struct Encounter {
        Ticket ticket;
        std::shared_ptr<const Group> group;
        std::vector<SlotState> slots;
        std::size_t confirmed{};
        Status status{Status::ready};
    };
    Population population_;
    Factory& factory_;
    std::unordered_map<FormID, Encounter> encounters_;
    // RefIDs are unique only while bound to a live, confirmed life.
    std::unordered_map<FormID, UID> live_;
    bool active_{};

    struct Guard {
        bool& active;
        explicit Guard(bool& value) : active(value) { active = true; }
        ~Guard() { active = false; }
    };
public:
    BirthHandoff(UID campaign, std::size_t limit, Factory& factory)
        : population_(campaign,limit), factory_(factory) {}

    // Always use the manager's immutable group. Check *all* representations
    // before allowing the first callback. A replay uses no extra draws.
    Batch prepare(Ticket t, Event event, Provider& provider, Choices& choices) {
        if (active_) return {Status::busy};
        Guard guard(active_);
        auto batch=population_.prepare(t,event,provider,choices);
        if (batch.status!=Status::ready) return batch;
        const auto it=encounters_.find(t.point);
        if (it!=encounters_.end()) {
            if (it->second.ticket!=t || it->second.group!=batch.value) return {Status::stale};
            if (it->second.status!=Status::ready) return {it->second.status};
            // A ready decision is not necessarily a delivered encounter.
            if (event==Event::consume && it->second.confirmed!=it->second.slots.size())
                return {Status::pending};
            return batch;
        }
        if (event==Event::consume) return {Status::pending};
        Encounter entry{t,batch.value,{}};
        entry.slots.reserve(batch.value->size());
        for (const auto& m:*batch.value) {
            if (m.ticket!=t || m.ordinal!=entry.slots.size() || !m.life.uid) {
                entry.status=Status::invalid;
                break;
            }
            auto numbers=numericInput(m);
            if (!numbers) {
                entry.status=Status::overflow;
                break;
            }
            entry.slots.push_back({*numbers});
        }
        const auto status=entry.status;
        if (status!=Status::ready) entry.slots.clear();
        encounters_.emplace(t.point,std::move(entry));
        if (status!=Status::ready) return {status};
        return batch;
    }

    // One callback at most per invocation. Both a lost reply and an
    // exception after a side effect require a lookup on the next call.
    Delivery deliver(Ticket t, std::size_t ordinal) {
        if (active_) return {Status::busy};
        Guard guard(active_);
        auto it=encounters_.find(t.point);
        if (it==encounters_.end() || it->second.ticket!=t) return {Status::stale};
        auto& e=it->second;
        if (e.status!=Status::ready) return {e.status};
        if (ordinal>=e.slots.size()) return {Status::invalid};
        auto& slot=e.slots[ordinal];
        if (slot.form) return {Status::ready,slot.form};
        const auto& m=(*e.group)[ordinal];
        const bool recover=slot.uncertain;
        if (!recover) {
            if (slot.attempt==UINT64_MAX) return {Status::overflow};
            ++slot.attempt;
            slot.uncertain=true;
        }
        const Attempt owner{t.campaign,m.life.uid,slot.attempt};
        const Receipt reply=recover ? factory_.recover(owner) : factory_.create(owner,m,slot.numbers);
        if (reply.owner!=owner) return {Status::reconcile};
        if (reply.outcome==Outcome::absent && !reply.form) {
            slot.uncertain=false;
            return {Status::pending};
        }
        if (reply.outcome!=Outcome::present || !reply.form) return {Status::reconcile};
        // Allocation failure here must leave the slot uncertain as well.
        if (!live_.emplace(reply.form,owner.life).second) return {Status::reconcile};
        slot.form=reply.form;
        slot.uncertain=false;
        ++e.confirmed;
        return {Status::ready,slot.form};
    }

    bool complete(Ticket t) const {
        const auto it=encounters_.find(t.point);
        return it!=encounters_.end() && it->second.ticket==t && it->second.status==Status::ready &&
               it->second.confirmed==it->second.slots.size();
    }

    // Called only for a confirmed engine reset, never for a cell unload.
    bool retire(Ticket t) {
        if (active_) return false;
        auto it=encounters_.find(t.point);
        // A missing entry may also be an interrupted allocation. Never
        // infer a refusal from absence, only retire a recorded decision.
        if (it==encounters_.end()) return population_.resetRefusal(t);
        if (it->second.ticket!=t ||
            (it->second.status==Status::ready && !complete(t)) || !population_.retire(t))
            return false;
        for (const auto& slot:it->second.slots) live_.erase(slot.form);
        encounters_.erase(it);
        return true;
    }
};
} // namespace komp::birth
