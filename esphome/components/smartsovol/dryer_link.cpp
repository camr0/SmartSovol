#include "dryer_link.h"

const char *outcomeName(Outcome o) {
    static const char *const names[] = {"none",   "pending", "ok",      "bad_range", "bad_state",
                                        "bad_op", "fault",   "unknown", "offline",   "busy",
                                        "updating", "locked"};
    return names[static_cast<uint8_t>(o)];
}

bool validStart(long tempC, long minutes, long fanPct) {
    if (tempC < 40 || tempC > 70 || tempC % 5 || fanPct < 10 || fanPct > 100 || fanPct % 10)
        return false;
    static const long durations[] = {1, 2, 3, 4, 5, 6, 8, 10, 12, 18, 24, 32, 48, 72, 96};
    for (const long hours : durations)
        if (minutes == hours * 60)
            return true;
    return false;
}

namespace {
Outcome ackOutcome(uint8_t result) {
    switch (result) {
        case SH01R_RES_OK: return Outcome::Ok;
        case SH01R_RES_BAD_RANGE: return Outcome::BadRange;
        case SH01R_RES_BAD_STATE: return Outcome::BadState;
        case SH01R_RES_FAULT: return Outcome::Fault;
        case SH01R_RES_LOCKED: return Outcome::Locked;
        default: return Outcome::BadOp;
    }
}
}  // namespace

bool DryerLink::receive(const uint8_t *data, size_t len, uint32_t now) {
    tick(now);
    sh01r_status_t s;
    if (len != SH01R_STATUS_LEN || !sh01r_status_unpack(data, &s)) {
        ++framesBad_;
        return false;
    }
    const bool rebooted = hasStatus_ && s.boot_id != status_.boot_id;
    status_ = s;
    hasStatus_ = fresh_ = true;
    lastRxMs_ = now;
    ++framesOk_;

    if (rebooted) {
        ++dryerReboots_;
        // It may have run the command before rebooting; either way it won't
        // now, and no ack for it can still come.
        if (cmd_.op != SH01R_OP_NOP)
            finish(Outcome::Unknown);
        lateSeq_ = -1;
    } else if (s.ack_result != SH01R_RES_NONE) {
        if (cmd_.op != SH01R_OP_NOP && s.ack_seq == cmd_.seq) {
            finish(ackOutcome(s.ack_result));
        } else if (s.ack_seq == lateSeq_) {
            last_.outcome = ackOutcome(s.ack_result);
            lateSeq_ = -1;
        }
    }
    return true;
}

void DryerLink::tick(uint32_t now) {
    // Latched, so a millis() wrap can't bring a long-dead link back online.
    if (fresh_ && now - lastRxMs_ >= kOfflineMs)
        fresh_ = false;
    if (cmd_.op != SH01R_OP_NOP && now - last_.sentMs >= kAckTimeoutMs)
        finish(Outcome::Unknown);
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
    cmd_ = {seq, op, temp_c, minutes, fan_pct, 0};  // echo: see commandFrame()
    lateSeq_ = -1;
    last_.id++;
    last_.op = op;
    last_.outcome = Outcome::Pending;
    last_.sentMs = now;
    return Outcome::Pending;
}

void DryerLink::commandFrame(uint8_t out[SH01R_CMD_LEN]) const {
    sh01r_cmd_t c = cmd_;
    // A command is only accepted after a status frame, and withdrawn when the
    // id changes, so this is the id it was made under. 0 = none seen yet.
    c.boot_echo = hasStatus_ ? status_.boot_id : 0;
    sh01r_cmd_pack(&c, out);
}

void DryerLink::finish(Outcome o) {
    const uint8_t seq = cmd_.seq;
    cmd_ = {};
    cmd_.seq = seq;
    lateSeq_ = o == Outcome::Unknown ? seq : -1;
    last_.outcome = o;
}
