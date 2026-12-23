#pragma once
// Plan 137. Single TES thread, one manager per campaign. No engine handles.
// The output is an input to MobInit preparation, never a playable actor.
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace komp {
using FormID = std::uint32_t;
using UID = std::uint64_t;

// One rule for every generated thing: its level comes from its parent and one
// throw of 0 to 99, rounded up, at least 1, and stays. The hero is the parent
// of a creature, the creature is the parent of its items (Unliminium 3.6, 6.1).
constexpr unsigned childLevel(unsigned parent, unsigned face) {
    const unsigned level = (parent * face + 79u) / 80u;
    return level ? level : 1;
}

enum class Origin { direct, list };
enum class Event { request, consume, repopulate };
enum class Status { ready, invalid, busy, stale, pending, reconcile, capacity, overflow };

struct Ticket {
    UID campaign;
    FormID point;
    FormID source; // species for a direct placement, LVLC for a list point
    std::uint32_t generation;
    Origin origin;
    bool eligible; // must come from the verified placement policy
    bool operator==(const Ticket&) const = default;
};
struct Row { FormID species; std::uint16_t count; };
using Roster = std::vector<Row>;

struct Member {
    UID uid;
    FormID species;
    unsigned face;
    unsigned level;
};
struct Decision {
    Ticket ticket;
    unsigned parent;
    std::vector<Member> members;
};
struct Result {
    Status status;
    std::shared_ptr<const Decision> value{};
};

// Missing selection response means unknown outcome, not an empty encounter.
// A provider must recover the same selection by ticket and draw by (campaign,
// uid), including if its response was lost. Unresolved data stays pending.
struct Provider {
    virtual ~Provider() = default;
    virtual std::optional<unsigned> parent(Ticket) = 0;
    virtual std::optional<Roster> select(Ticket, unsigned parent) = 0;
    virtual std::optional<Roster> recover(Ticket) = 0;
    virtual std::optional<unsigned> face(UID campaign, UID uid) = 0;
};

class EncounterManager {
    struct Entry {
        Ticket ticket;
        bool closed{};
        bool selecting{};
        std::optional<Roster> roster{};
        std::shared_ptr<Decision> decision{};
        std::size_t next{};
        Status status{Status::pending};
    };
    const UID campaign_;
    const std::size_t capacity_;
    UID last_;
    std::unordered_map<FormID,Entry> points_;
    std::size_t pending_{};
    bool active_{};
    bool restoreRequired_{};

    struct Guard {
        bool& active;
        explicit Guard(bool& state) : active(state) { active = true; }
        ~Guard() { active = false; }
    };

    // Validate every row and allocate the entire vector before reserving IDs.
    // An allocation failure leaves the selected roster available for retry.
    Status reserve(Entry& entry) {
        std::size_t total = 0;
        for (auto row : *entry.roster) {
            if (!row.species || !row.count) return Status::invalid;
            if (row.count > capacity_ - total) return Status::capacity;
            total += row.count;
        }
        if (total > std::numeric_limits<UID>::max() - last_) return Status::overflow;
        auto& members = entry.decision->members;
        if (total > members.max_size()) return Status::capacity;
        members.reserve(total);
        for (auto row : *entry.roster)
            for (unsigned i = 0; i < row.count; ++i)
                members.push_back({++last_,row.species,0,0});
        entry.roster.reset();
        return Status::pending;
    }

    Result prepare(Entry& e, Provider& provider) {
        auto& d = *e.decision;
        if (!d.parent) {
            const auto parent = provider.parent(e.ticket);
            if (!parent) return {Status::pending};
            if (!*parent || *parent > 32767) return {Status::invalid};
            d.parent = *parent;
        }
        if (d.members.empty()) {
            if (!e.roster) {
                if (e.ticket.origin == Origin::direct) {
                    e.roster = Roster{{e.ticket.source,1}};
                } else if (e.selecting) {
                    e.roster = provider.recover(e.ticket);
                } else {
                    e.selecting = true; // set before the external call, including exceptions
                    e.roster = provider.select(e.ticket,d.parent);
                }
                if (!e.roster) return {Status::reconcile};
            }
            e.status = reserve(e);
            if (e.status != Status::pending) {
                // Terminal refusal. No IDs or faces were assigned and no
                // further selection is allowed, so keep only the ticket/status.
                e.roster.reset();
                e.decision.reset();
                return {e.status};
            }
        }
        while (e.next < d.members.size()) {
            auto& member = d.members[e.next];
            const auto face = provider.face(campaign_,member.uid);
            if (!face) return {Status::pending};
            if (*face > 99) {
                e.status = Status::invalid;
                return {e.status};
            }
            member.face = *face;
            member.level = childLevel(d.parent,member.face);
            if (member.level > 32767) {
                e.status = Status::overflow;
                return {e.status};
            }
            ++e.next;
        }
        --pending_;
        e.status = Status::ready;
        return {Status::ready,e.decision};
    }

public:
    // capacity is a resource budget for this provider, independent of level.
    explicit EncounterManager(UID campaign, std::size_t capacity, UID last = 0)
        : campaign_(campaign), capacity_(capacity), last_(last) {
        if (!campaign || !capacity) throw std::invalid_argument("invalid encounter scope");
    }
    EncounterManager(const EncounterManager&) = delete;
    EncounterManager& operator=(const EncounterManager&) = delete;

    // consume only looks up an already completed decision. No provider calls.
    Result resolve(Ticket t, Event event, Provider& provider) {
        if (active_) return {Status::busy};
        if (restoreRequired_) return {Status::reconcile};
        if (t.campaign != campaign_ || !t.eligible || !t.point || !t.source || !t.generation ||
            (t.origin != Origin::list && t.origin != Origin::direct) ||
            (event != Event::request && event != Event::consume && event != Event::repopulate))
            return {Status::invalid};
        Guard lock(active_);
        auto it = points_.find(t.point);
        if (it != points_.end() && !it->second.closed) {
            auto& e = it->second;
            if (e.ticket != t) return {Status::stale};
            if (e.status == Status::ready) return {e.status,e.decision};
            if (e.status != Status::pending) return {e.status};
            if (event == Event::consume) {
                // A ready container without a prior selection cannot be regenerated.
                if (!e.selecting && e.decision->members.empty() && !e.roster)
                    e.status = Status::reconcile;
                return {Status::reconcile};
            }
            return prepare(e,provider);
        }
        // Check the source and next generation before any orphan can replace
        // the tombstone. Stale input cannot invalidate a legitimate reset.
        if (it == points_.end()) {
            if (event == Event::repopulate || t.generation != 1) return {Status::stale};
        } else {
            const auto& old = it->second.ticket;
            if (event == Event::request || t.generation != old.generation+1u ||
                old.source != t.source || old.origin != t.origin) return {Status::stale};
        }
        if (event == Event::consume) {
            // A missing decision needs a verified campaign restore, not a new
            // provider call. This isolated manager cannot certify the save.
            Entry orphan{t};
            orphan.status = Status::reconcile;
            // External selection already happened. If insertion throws, even
            // allocating a second entry to remember the failure is unsafe.
            restoreRequired_ = true;
            points_.insert_or_assign(t.point,std::move(orphan));
            ++pending_;
            restoreRequired_ = false;
            return {Status::reconcile};
        }
        Entry entry{t};
        entry.decision = std::make_shared<Decision>(Decision{t,0,{}});
        auto& added = points_.insert_or_assign(t.point,std::move(entry)).first->second;
        ++pending_;
        return prepare(added,provider);
    }

    // Only the engine's confirmed retirement event can call this method.
    // Previous read-only results remain valid until their readers release them.
    bool retire(Ticket t) {
        if (active_ || restoreRequired_) return false;
        auto it = points_.find(t.point);
        if (it == points_.end() || it->second.ticket != t || it->second.status != Status::ready)
            return false;
        it->second.closed = true;
        it->second.decision.reset();
        return true;
    }
    // The engine has reset a point that fell back to the stock path. Only
    // terminal selection failures can be discarded. Pending ownership and
    // missing restore data require reconciliation, never a new generation.
    bool resetRefusal(Ticket t) {
        if (active_ || restoreRequired_) return false;
        auto it=points_.find(t.point);
        if (it==points_.end() || it->second.closed || it->second.ticket!=t) return false;
        auto& e=it->second;
        if (e.status!=Status::invalid && e.status!=Status::capacity &&
            e.status!=Status::overflow) return false;
        e.closed=true;
        e.decision.reset();
        --pending_;
        return true;
    }
    bool hasUnfinishedWork() const { return active_ || restoreRequired_ || pending_ != 0; }
    std::size_t points() const { return points_.size(); }
    UID lastUID() const { return last_; }
};
} // namespace komp
