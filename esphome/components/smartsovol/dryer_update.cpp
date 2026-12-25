#include "dryer_update.h"

#include <stdio.h>

namespace {
const char *failureText(UpdateFailure f) {
    switch (f) {
        case UpdateFailure::Drying: return "refused: dryer is drying";
        case UpdateFailure::Fault: return "refused: dryer has a fault";
        case UpdateFailure::Unsupported: return "refused: dryer firmware can't update";
        case UpdateFailure::Locked: return "refused: too many wrong codes, power-cycle the dryer to try again";
        case UpdateFailure::Refused: return "refused by the dryer";
        case UpdateFailure::Offline: return "refused: dryer offline";
        case UpdateFailure::Busy: return "refused: another command is pending";
        case UpdateFailure::NoBootloader: return "failed: dryer did not enter update mode";
        case UpdateFailure::LostDryer: return "failed: lost contact with the dryer";
        case UpdateFailure::Cancelled: return "failed: cancelled";
        case UpdateFailure::Code: return "failed: wrong code too many times, power-cycle the dryer to try again";
        case UpdateFailure::Timeout: return "failed: timed out";
        case UpdateFailure::Header: return "failed: dryer rejected the image";
        case UpdateFailure::Flash: return "failed: flash error";
        case UpdateFailure::Crc: return "failed: image check (CRC) failed";
        case UpdateFailure::Aborted: return "failed: cancelled";
        case UpdateFailure::Entropy: return "failed: dryer could not make a random code";
        default: return "failed";
    }
}

UpdateFailure bootFailure(uint8_t reason) {
    switch (reason) {
        case SH01B_FAIL_CODE: return UpdateFailure::Code;
        case SH01B_FAIL_TIMEOUT: return UpdateFailure::Timeout;
        case SH01B_FAIL_HEADER: return UpdateFailure::Header;
        case SH01B_FAIL_FLASH: return UpdateFailure::Flash;
        case SH01B_FAIL_CRC: return UpdateFailure::Crc;
        case SH01B_FAIL_ABORTED: return UpdateFailure::Aborted;
        case SH01B_FAIL_ENTROPY: return UpdateFailure::Entropy;
        default: return UpdateFailure::BootOther;
    }
}

UpdateFailure ackFailure(Outcome o) {
    switch (o) {
        case Outcome::BadState: return UpdateFailure::Drying;
        case Outcome::Fault: return UpdateFailure::Fault;
        case Outcome::BadOp: return UpdateFailure::Unsupported;
        case Outcome::Locked: return UpdateFailure::Locked;
        default: return UpdateFailure::Refused;
    }
}
}  // namespace

void DryerUpdate::start(DryerLink &link, uint32_t now) {
    if (image_.data == nullptr || busy(now))
        return;
    const Outcome o = link.submit(SH01R_OP_ENTER_UPDATE, 0, 0, 0, now);
    if (o != Outcome::Pending) {
        fail(o == Outcome::Busy ? UpdateFailure::Busy : UpdateFailure::Offline);
        return;
    }
    requestId_ = link.last().id;
    startMs_ = now;
    abort_ = false;
    phase_ = UpdatePhase::Requested;
    failure_ = UpdateFailure::None;
}

bool DryerUpdate::submitCode(const char *code, uint32_t now) {
    if (image_.data == nullptr || !present(now) || phase_ != UpdatePhase::WaitCode)
        return false;
    for (size_t i = 0; i < SH01B_CODE_LEN; ++i)
        if (code[i] < '0' || code[i] > '9')
            return false;
    if (code[SH01B_CODE_LEN] != '\0')
        return false;
    for (size_t i = 0; i < SH01B_CODE_LEN; ++i)
        code_[i] = static_cast<uint8_t>(code[i]);
    codePending_ = true;
    codeSession_ = status_.session;
    codeTries_ = status_.detail;
    return true;
}

void DryerUpdate::cancel(uint32_t now) {
    codePending_ = false;
    if (present(now) && (phase_ == UpdatePhase::WaitCode || phase_ == UpdatePhase::Sending)) {
        abort_ = true;
        abortSession_ = status_.session;
    } else if (phase_ == UpdatePhase::Requested || phase_ == UpdatePhase::WaitDryer) {
        // The dryer may still reboot into the bootloader: abort that session.
        abort_ = true;
        abortSession_ = 0;
        fail(UpdateFailure::Cancelled);
    }
}

bool DryerUpdate::receive(const uint8_t *data, size_t len, uint32_t now) {
    sh01b_status_t s;
    if (len != SH01B_STATUS_LEN || !sh01b_status_unpack(data, &s) || s.session == 0)
        return false;
    if (!present_ || s.session != status_.session) {
        // A new bootloader entry. A cancel made while waiting for it applies.
        if (abort_ && abortSession_ == 0)
            abortSession_ = s.session;
        else
            abort_ = false;
    }
    status_ = s;
    present_ = true;
    lastRxMs_ = now;
    lostSending_ = false;

    // A code is for the prompt it was typed at. Once the bootloader has moved
    // on (a verdict, a timeout, a new session), sending it would cost a try.
    if (s.session != codeSession_ || s.state != SH01B_STATE_WAIT_CODE || s.detail != codeTries_)
        codePending_ = false;

    switch (s.state) {
        case SH01B_STATE_WAIT_CODE: phase_ = UpdatePhase::WaitCode; break;
        case SH01B_STATE_RECEIVING: phase_ = UpdatePhase::Sending; break;
        case SH01B_STATE_DONE:
            phase_ = UpdatePhase::Done;
            abort_ = false;
            break;
        case SH01B_STATE_FAILED:
            fail(bootFailure(s.detail));
            abort_ = false;
            break;
        default: break;  // a newer bootloader's state: keep the last phase
    }
    if (phase_ != UpdatePhase::Failed)
        failure_ = UpdateFailure::None;

    // The dryer reads the reply loaded now at its next exchange, after acting
    // on the one loaded before, which it read right after writing this status.
    // If that one carries the chunk this status asks for, the next status will
    // ask for the chunk after it, so load that: a chunk on every exchange
    // instead of every other one.
    const bool ahead = dataLoaded_ && dataOffset_ == s.want_offset;
    dataOffset_ = static_cast<uint16_t>(ahead ? s.want_offset + SH01B_CHUNK : s.want_offset);
    dataLoaded_ = s.state == SH01B_STATE_RECEIVING && image_.data != nullptr && !(abort_ && abortSession_ == s.session);
    return true;
}

void DryerUpdate::lose() {
    present_ = false;
    abort_ = false;
    if (phase_ == UpdatePhase::WaitCode || phase_ == UpdatePhase::Sending) {
        lostSending_ = phase_ == UpdatePhase::Sending;
        fail(UpdateFailure::LostDryer);
    }
}

void DryerUpdate::appRunning(const sh01r_status_t &app) {
    if (present_)
        lose();
    if (!lostSending_)
        return;
    lostSending_ = false;
    if (phase_ == UpdatePhase::Failed && failure_ == UpdateFailure::LostDryer && app.fw_major == image_.major &&
        app.fw_minor == image_.minor) {
        phase_ = UpdatePhase::Done;
        failure_ = UpdateFailure::None;
    }
}

void DryerUpdate::tick(const DryerLink &link, uint32_t now) {
    // Latched, so a millis() wrap can't bring the bootloader back.
    if (present_ && now - lastRxMs_ >= kPresentMs)
        lose();
    if (phase_ == UpdatePhase::Requested && link.last().id == requestId_) {
        const Outcome o = link.last().outcome;
        if (o == Outcome::Ok || o == Outcome::Unknown)  // Unknown: it may have reset already
            phase_ = UpdatePhase::WaitDryer;
        else if (o != Outcome::Pending)
            fail(ackFailure(o));
    }
    const bool waiting = phase_ == UpdatePhase::Requested || phase_ == UpdatePhase::WaitDryer;
    if ((waiting || (abort_ && abortSession_ == 0)) && now - startMs_ >= kEnterTimeoutMs) {
        abort_ = false;
        if (waiting)
            fail(UpdateFailure::NoBootloader);
    }
}

void DryerUpdate::replyFrame(uint8_t out[SH01B_REPLY_LEN]) const {
    sh01b_reply_t r{};
    r.session_echo = status_.session;
    if (abort_ && abortSession_ == status_.session) {
        r.type = SH01B_REPLY_ABORT;
    } else if (codePending_) {
        r.type = SH01B_REPLY_CODE;
        r.session_echo = codeSession_;
        for (size_t i = 0; i < SH01B_CODE_LEN; ++i)
            r.code[i] = code_[i];
        r.image_len = image_.len;
        r.image_crc = image_.crc;
        r.image_major = image_.major;
        r.image_minor = image_.minor;
    } else if (status_.state == SH01B_STATE_RECEIVING && image_.data != nullptr) {
        r.type = SH01B_REPLY_DATA;
        r.offset = dataOffset_;
        for (uint32_t i = 0; i < SH01B_CHUNK; ++i) {
            const uint32_t at = static_cast<uint32_t>(r.offset) + i;
            r.data[i] = at < image_.len ? image_.data[at] : 0xFF;
        }
    } else {
        r.type = SH01B_REPLY_NONE;
    }
    sh01b_reply_pack(&r, out);
}

int DryerUpdate::progress() const {
    if (phase_ != UpdatePhase::Sending)
        return -1;
    const uint32_t len = status_.image_len != 0 ? status_.image_len : image_.len;
    const uint32_t pct = len != 0 ? status_.want_offset * 100u / len : 0;
    return static_cast<int>(pct > 99 ? 99 : pct);
}

void DryerUpdate::describe(char *out, size_t size) const {
    switch (phase_) {
        case UpdatePhase::Idle: snprintf(out, size, "idle"); break;
        case UpdatePhase::Requested:
        case UpdatePhase::WaitDryer: snprintf(out, size, "waiting for dryer"); break;
        case UpdatePhase::WaitCode: {
            const unsigned tries = status_.detail;
            snprintf(out, size, "%s the code shown on the dryer (%u %s left)",
                     tries < SH01B_CODE_TRIES ? "wrong code, enter" : "enter", tries,
                     tries == 1 ? "try" : "tries");
            break;
        }
        case UpdatePhase::Sending: snprintf(out, size, "flashing %d%%", progress()); break;
        case UpdatePhase::Done: snprintf(out, size, "done, now %u.%u", image_.major, image_.minor); break;
        case UpdatePhase::Failed: snprintf(out, size, "%s", failureText(failure_)); break;
    }
}

void DryerUpdate::fail(UpdateFailure f) {
    phase_ = UpdatePhase::Failed;
    failure_ = f;
    codePending_ = false;
}
