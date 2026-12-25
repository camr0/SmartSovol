// What the "State" and "Last command" text sensors say. No framework
// dependencies; tested in esphome/test.
#pragma once

#include <stdio.h>

#include "dryer_link.h"

inline const char *opName(uint8_t op) {
    static const char *const names[] = {"nop",      "start",   "stop",
                                        "set_temp", "set_fan", "set_remaining"};
    return op < 6 ? names[op] : "unknown";
}

inline const char *stateName(bool online, uint8_t state) {
    static const char *const names[] = {"off", "standby", "drying", "finished", "fault"};
    if (!online)
        return "offline";
    return state < 5 ? names[state] : "unknown";
}

// "<n> <op> <outcome>" for the latest command attempt, accepted or not.
// DryerLink only records accepted ones.
class CommandLog {
public:
    // linkId is DryerLink::last().id for an accepted command, else 0.
    void record(uint8_t op, Outcome outcome, uint32_t linkId = 0) {
        ++count_;
        op_ = op;
        outcome_ = outcome;
        linkId_ = linkId;
    }
    // Takes over the ack, timeout or late ack of an accepted command.
    void follow(const CommandRecord &last) {
        if (linkId_ != 0 && last.id == linkId_)
            outcome_ = last.outcome;
    }
    // Empty until the first attempt.
    void format(char *out, size_t size) const {
        if (count_ == 0)
            snprintf(out, size, "%s", "");
        else
            snprintf(out, size, "%lu %s %s", static_cast<unsigned long>(count_), opName(op_),
                     outcomeName(outcome_));
    }

private:
    uint32_t count_ = 0;
    uint32_t linkId_ = 0;
    uint8_t op_ = SH01R_OP_NOP;
    Outcome outcome_ = Outcome::None;
};
