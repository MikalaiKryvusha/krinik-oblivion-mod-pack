#pragma once
// Plan 140. Reconcile one *private*, completely initialized TES reference.
// No native pointer is stored here. The owner of the synchronous TES call
// must recheck the same observation at the write, without yielding.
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
    // Meaningful only while the body is owned. Freed memory is never read.
    Binding actual;
    // The adapter's own record of the allocation. It is cleared before the
    // native destructor starts, so a lost reply can never free twice.
    Membership body;
    Membership map, process;
    bool settled; // previous writer has finished, no late completion
};

// destroy is one synchronous call on the TES thread: the engine's own
// SetTemporary, which withdraws our map entry by number, then the deleting
// destructor. A temporary form skips every removal by number, so nothing may
// run between the two and no later cleanup of this body exists.
enum class Step { reconcile, insertForm, addProcess, destroy, destroyed, registered };

class Registration {
    enum class Phase { initial, inserting, adding, destroying, destroyed, registered };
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
        // Final. The number may already belong to somebody else.
        if (phase_==Phase::destroyed) return Step::destroyed;
        if (seen.body==Membership::missing) {
            if (phase_!=Phase::destroying || !seen.settled) return Step::reconcile;
            phase_=Phase::destroyed;
            return Step::destroyed;
        }
        if (seen.body!=Membership::owned || seen.actual!=binding_) return Step::reconcile;
        cancelling_ |= cancel;
        if (!seen.settled) return Step::reconcile;
        const bool present=seen.map==Membership::owned;
        const bool listed=seen.process==Membership::owned;
        if ((!present && seen.map!=Membership::missing) ||
            (!listed && seen.process!=Membership::missing) || (listed && !present))
            return Step::reconcile;

        if (phase_==Phase::registered)
            return present && listed ? Step::registered : Step::reconcile;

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
            phase_=Phase::destroying;
            return Step::destroy;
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
