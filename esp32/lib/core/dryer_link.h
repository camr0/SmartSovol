// Command state machine and status handling for the SH01 remote link
// (docs/PROTOCOL.md). No Arduino dependencies and not thread-safe: the caller
// passes in the time and provides locking.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "sh01_remote.h"

enum class Outcome : uint8_t {
    None,     // no command yet
    Pending,  // presented to the dryer, waiting for the ack
    Ok,
    BadRange,
    BadState,
    BadOp,
    Fault,
    Timeout,  // no ack within kAckTimeoutMs; frame withdrawn
    Offline,  // rejected: no recent status frame
    Busy      // rejected: another command is in flight
};

const char *outcomeName(Outcome o);

struct CommandRecord {
    uint32_t id = 0;  // counts accepted commands, 0 = none
    uint8_t op = SH01R_OP_NOP;
    Outcome outcome = Outcome::None;
    uint32_t sentMs = 0;
};

class DryerLink {
public:
    static constexpr uint32_t kAckTimeoutMs = 10000;
    static constexpr uint32_t kOfflineMs = 5000;

    // A frame written by the dryer. False (and ignored) if malformed.
    bool receive(const uint8_t *data, size_t len, uint32_t now);
    // Expires the pending command and the online state. Call often.
    void tick(uint32_t now);
    // Returns Pending if accepted (see last().id), else Offline or Busy.
    Outcome submit(uint8_t op, uint8_t temp_c, uint16_t minutes, uint8_t fan_pct, uint32_t now);
    // The frame the dryer should read right now.
    void commandFrame(uint8_t out[SH01R_CMD_LEN]) const;

    bool online(uint32_t now) const { return fresh_ && now - lastRxMs_ < kOfflineMs; }
    bool hasStatus() const { return hasStatus_; }
    const sh01r_status_t &status() const { return status_; }
    const CommandRecord &last() const { return last_; }
    uint32_t lastRxMs() const { return lastRxMs_; }
    uint32_t framesOk() const { return framesOk_; }
    uint32_t framesBad() const { return framesBad_; }

private:
    sh01r_status_t status_{};
    sh01r_cmd_t cmd_{};  // op is NOP when idle; seq is kept
    CommandRecord last_{};
    bool hasStatus_ = false;
    bool fresh_ = false;
    uint32_t lastRxMs_ = 0;
    uint32_t framesOk_ = 0;
    uint32_t framesBad_ = 0;

    void finish(Outcome o);
};
