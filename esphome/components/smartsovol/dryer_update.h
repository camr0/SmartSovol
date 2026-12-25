// Bridge side of the dryer firmware update (docs/UPDATE.md): talks to the HC32
// bootloader and serves the bundled image. No framework dependencies and not
// thread-safe, like DryerLink: the caller passes in the time and locks.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "dryer_link.h"
#include "sh01_boot.h"

// The HC32 application binary embedded at compile time.
struct FirmwareImage {
    const uint8_t *data = nullptr;  // nullptr = no image bundled
    uint16_t len = 0;               // 1..SH01B_APP_MAX
    uint32_t crc = 0;               // sh01b_crc32 over len bytes
    uint8_t major = 0, minor = 0;   // from its sh01b_app_info_t
};

enum class UpdatePhase : uint8_t {
    Idle,
    Requested,  // ENTER_UPDATE sent, waiting for the ack
    WaitDryer,  // acked, waiting for the bootloader's first frame
    WaitCode,   // the bootloader shows a code
    Sending,    // the bootloader is receiving the image
    Done,
    Failed      // see failure()
};

enum class UpdateFailure : uint8_t {
    None,
    // Before the bootloader runs.
    Drying,       // ENTER_UPDATE refused with BAD_STATE
    Fault,        // refused with FAULT
    Unsupported,  // refused with BAD_OP: the dryer firmware predates updates
    Locked,       // refused with LOCKED: power-cycle the dryer first
    Refused,      // any other refusal
    Offline,      // no status from the dryer
    Busy,         // another command is pending
    NoBootloader, // acked, but no bootloader frame came
    // While the bootloader runs.
    LostDryer,    // its frames stopped before DONE or FAILED
    Cancelled,    // cancelled before the bootloader showed up
    // Reported by the bootloader (sh01b_fail_t).
    Code,
    Timeout,
    Header,
    Flash,
    Crc,
    Aborted,
    Entropy,
    BootOther     // a reason this bridge doesn't know
};

class DryerUpdate {
public:
    // From the request to the bootloader's first frame. The app resets right
    // after its ack, and the bootloader polls every SH01B_POLL_IDLE_MS.
    static constexpr uint32_t kEnterTimeoutMs = 20000;
    // Without a bootloader frame for this long it has gone. It pauses for
    // erasing after a right code, well under a second.
    static constexpr uint32_t kPresentMs = 3000;

    void setImage(const FirmwareImage &image) { image_ = image; }
    const FirmwareImage &image() const { return image_; }

    // Starts an update ("Dryer firmware" install): sends ENTER_UPDATE through link.
    void start(DryerLink &link, uint32_t now);
    // "Dryer update code". False if not waiting for a code or not 4 digits.
    bool submitCode(const char *code, uint32_t now);
    // Ends the update: ABORT to the bootloader, or stop waiting for it.
    void cancel(uint32_t now);

    // A frame with magic SH01B_STATUS_MAGIC. False (and ignored) if malformed.
    bool receive(const uint8_t *data, size_t len, uint32_t now);
    // A valid application status frame came: the bootloader has gone. An
    // app running the bundled version after a transfer means DONE was missed.
    void appRunning(const sh01r_status_t &app);
    // Follows the ENTER_UPDATE ack and expires timeouts. Call often.
    void tick(const DryerLink &link, uint32_t now);

    // The bootloader is talking to us: answer it with reply frames.
    bool present(uint32_t now) const { return present_ && now - lastRxMs_ < kPresentMs; }
    // Normal commands must wait: the dryer is in, or on its way to, the bootloader.
    bool busy(uint32_t now) const {
        return present(now) || phase_ == UpdatePhase::Requested || phase_ == UpdatePhase::WaitDryer;
    }
    // The reply for the bootloader's reads: ABORT, CODE, DATA or NONE. A CODE
    // stays until the status shows the bootloader consumed it; the bootloader
    // ignores it meanwhile (shown < 3 s, or the guess it just refused). DATA
    // carries the chunk the bootloader will want when it reads it (see receive).
    void replyFrame(uint8_t out[SH01B_REPLY_LEN]) const;

    UpdatePhase phase() const { return phase_; }
    UpdateFailure failure() const { return failure_; }
    // From the request until DONE or FAILED.
    bool active() const {
        return phase_ == UpdatePhase::Requested || phase_ == UpdatePhase::WaitDryer ||
               phase_ == UpdatePhase::WaitCode || phase_ == UpdatePhase::Sending;
    }
    // Percent of the image written while sending (0..99), else -1.
    int progress() const;
    // The "Dryer update" text.
    void describe(char *out, size_t size) const;

private:
    FirmwareImage image_;
    UpdatePhase phase_ = UpdatePhase::Idle;
    UpdateFailure failure_ = UpdateFailure::None;
    sh01b_status_t status_{};  // the bootloader's last status
    bool present_ = false;
    uint32_t lastRxMs_ = 0;
    uint32_t startMs_ = 0;
    uint32_t requestId_ = 0;  // DryerLink id of our ENTER_UPDATE
    // A submitted code, until the bootloader's status moves on.
    bool codePending_ = false;
    uint8_t code_[SH01B_CODE_LEN]{};
    uint16_t codeSession_ = 0;
    uint8_t codeTries_ = 0;
    // ABORT for abortSession_; 0 = the next session that shows up.
    bool abort_ = false;
    uint16_t abortSession_ = 0;
    // The DATA reply loaded after the last status, if any, and its offset.
    bool dataLoaded_ = false;
    uint16_t dataOffset_ = 0;
    // Contact was lost while the image was being sent: the app showing up with
    // the bundled version means it was written after all.
    bool lostSending_ = false;

    void fail(UpdateFailure f);
    void lose();
};
