#pragma once
// Plan 140. Reconcile one *private*, completely initialized TES reference.
// No native pointer is stored here. The owner of the synchronous TES call
// must recheck the same observation at the write, without yielding.
// A detached reference still owns resources. It is not an absent receipt.
#include "birth_handoff.hpp"

namespace komp::birth {

struct Binding {
    Attempt owner;
    FormID form;
    bool operator==(const Binding&) const = default;
};

enum class Membership { unknown, missing, owned, conflict };
struct Observation {
    // Independently recovered from the current allocation, not the request.
    Binding actual;
    Membership map, process;
    bool settled; // previous writer has finished, no late completion
};
enum class Step { reconcile, insertForm, addProcess, withdrawForm, detached, registered };

class Registration {
    enum class Phase { initial, inserting, adding, withdrawing, detached, registered };
    const Binding binding_;
    Phase phase_{Phase::initial};
    bool cancelling_{};

public:
    explicit Registration(Binding value) : binding_(value) {
        if (!value.owner.campaign || !value.owner.life || !value.owner.number || !value.form)
            throw std::invalid_argument("missing registration identity");
    }
    Registration(const Registration&)=delete;
    Registration& operator=(const Registration&)=delete;

    // One decision for each new observation. Disagreement or uncertain
    // ownership never authorizes a write. Neither read scans the world.
    Step observe(const Observation& seen, bool cancel=false) noexcept {
        if (seen.actual!=binding_) return Step::reconcile;
        cancelling_ |= cancel;
        if (!seen.settled) return Step::reconcile;
        const bool present=seen.map==Membership::owned;
        const bool listed=seen.process==Membership::owned;
        if ((!present && seen.map!=Membership::missing) ||
            (!listed && seen.process!=Membership::missing) || (listed && !present))
            return Step::reconcile;

        if (phase_==Phase::registered)
            return present && listed ? Step::registered : Step::reconcile;
        if (phase_==Phase::detached)
            return !present && !listed ? Step::detached : Step::reconcile;

        // A lost response to an add is not a request to add a second node.
        if (listed) {
            if (phase_!=Phase::adding) return Step::reconcile;
            phase_=Phase::registered;
            return Step::registered;
        }
        // Losing a previously observed form while completing the second
        // registration might mean retirement or reuse. Never recreate it.
        if (!present && phase_==Phase::adding) return Step::reconcile;
        if (present && phase_==Phase::initial) return Step::reconcile;
        if (cancelling_) {
            if (present) {
                phase_=Phase::withdrawing;
                return Step::withdrawForm;
            }
            phase_=Phase::detached;
            return Step::detached;
        }
        if (!present) {
            phase_=Phase::inserting;
            return Step::insertForm;
        }
        phase_=Phase::adding;
        return Step::addProcess;
    }
};
} // namespace komp::birth
