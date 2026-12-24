#include "dryer_link.h"

const char *outcomeName(Outcome o) {
    static const char *const names[] = {"none",   "pending", "ok",      "bad_range", "bad_state",
                                        "bad_op", "fault",   "timeout", "offline",   "busy"};
    return names[static_cast<uint8_t>(o)];
}

bool DryerLink::receive(const uint8_t *data, size_t len, uint32_t now) {
    tick(now);
    sh01r_status_t s;
    if (len != SH01R_STATUS_LEN || !sh01r_status_unpack(data, &s)) {
        ++framesBad_;
        return false;
    }
    status_ = s;
    hasStatus_ = fresh_ = true;
    lastRxMs_ = now;
    ++framesOk_;

    // ack_result NONE means the dryer has processed nothing since it booted.
    if (cmd_.op != SH01R_OP_NOP && s.ack_result != SH01R_RES_NONE && s.ack_seq == cmd_.seq) {
        switch (s.ack_result) {
            case SH01R_RES_OK: finish(Outcome::Ok); break;
            case SH01R_RES_BAD_RANGE: finish(Outcome::BadRange); break;
            case SH01R_RES_BAD_STATE: finish(Outcome::BadState); break;
            case SH01R_RES_FAULT: finish(Outcome::Fault); break;
            default: finish(Outcome::BadOp); break;
        }
    }
    return true;
}

void DryerLink::tick(uint32_t now) {
    // Latched, so a millis() wrap can't bring a long-dead link back online.
    if (fresh_ && now - lastRxMs_ >= kOfflineMs)
        fresh_ = false;
    if (cmd_.op != SH01R_OP_NOP && now - last_.sentMs >= kAckTimeoutMs)
        finish(Outcome::Timeout);
}

Outcome DryerLink::submit(uint8_t op, uint8_t temp_c, uint16_t minutes, uint8_t fan_pct,
                          uint32_t now) {
    tick(now);
    if (cmd_.op != SH01R_OP_NOP)
        return Outcome::Busy;
    if (!online(now))
        return Outcome::Offline;

    uint8_t seq = static_cast<uint8_t>(cmd_.seq + 1u);
    // After an ESP32 reboot our counter restarts, but the dryer still ignores
    // the last seq it processed.
    if (status_.ack_result != SH01R_RES_NONE && seq == status_.ack_seq)
        ++seq;
    cmd_ = {seq, op, temp_c, minutes, fan_pct};
    last_.id++;
    last_.op = op;
    last_.outcome = Outcome::Pending;
    last_.sentMs = now;
    return Outcome::Pending;
}

void DryerLink::commandFrame(uint8_t out[SH01R_CMD_LEN]) const { sh01r_cmd_pack(&cmd_, out); }

void DryerLink::finish(Outcome o) {
    const uint8_t seq = cmd_.seq;
    cmd_ = {};
    cmd_.seq = seq;
    last_.outcome = o;
}
