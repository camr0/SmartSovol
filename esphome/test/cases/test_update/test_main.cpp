// DryerUpdate against a simulated bootloader and bus. The bus behaves like
// DryerBus with the link task: the dryer reads right after it writes, so it
// gets the frames prepared after its previous status (one exchange of lag).
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include "dryer_update.h"

void setUp() {}
void tearDown() {}

static const uint16_t kLen = 1000;  // not a multiple of 16: the last chunk is padded
static uint8_t imageBytes[kLen];

static FirmwareImage image() {
    for (uint16_t i = 0; i < kLen; ++i)
        imageBytes[i] = static_cast<uint8_t>(i * 7 + 3);
    return {imageBytes, kLen, sh01b_crc32(0, imageBytes, kLen), 1, 1};
}

// The HC32 bootloader as docs/UPDATE.md and boot/boot.c describe it.
static const uint32_t kCodeMinMs = 3000;  // SH01_BOOT_CODE_MIN_MS

struct Bootloader {
    uint16_t session = 0x1234;
    uint8_t state = SH01B_STATE_WAIT_CODE;
    uint8_t detail = SH01B_CODE_TRIES;
    char code[5] = "4711";
    uint32_t shownAt = 0;  // when code went on the display
    char rejected[5] = "";  // the last wrong guess
    uint16_t want = 0, imageLen = 0;
    uint32_t imageCrc = 0;
    uint8_t flash[SH01B_APP_MAX];
    unsigned codesSeen = 0;     // CODE replies for this session
    unsigned codesCounted = 0;  // of those, guesses that counted

    Bootloader() { memset(flash, 0xFF, sizeof flash); }

    void showCode(const char *c, uint32_t now) {
        strcpy(code, c);
        shownAt = now;
    }

    void status(uint8_t out[SH01B_STATUS_LEN]) const {
        sh01b_status_t s{};
        s.session = session;
        s.state = state;
        s.detail = detail;
        s.want_offset = want;
        s.image_len = imageLen;
        s.boot_major = 1;
        s.flags = SH01B_FLAG_APP_VALID;
        sh01b_status_pack(&s, out);
    }

    void reply(const uint8_t in[SH01B_REPLY_LEN], uint32_t now) {
        sh01b_reply_t r;
        if (!sh01b_reply_unpack(in, &r) || r.session_echo != session)
            return;
        if (r.type == SH01B_REPLY_ABORT && (state == SH01B_STATE_WAIT_CODE || state == SH01B_STATE_RECEIVING)) {
            state = SH01B_STATE_FAILED;
            detail = SH01B_FAIL_ABORTED;
        } else if (r.type == SH01B_REPLY_CODE && state == SH01B_STATE_WAIT_CODE) {
            ++codesSeen;
            // Too early to have been typed, or the guess just refused.
            if (now - shownAt < kCodeMinMs || memcmp(r.code, rejected, SH01B_CODE_LEN) == 0)
                return;
            ++codesCounted;
            if (memcmp(r.code, code, SH01B_CODE_LEN) != 0) {
                memcpy(rejected, r.code, SH01B_CODE_LEN);
                code[3] = static_cast<char>(code[3] == '9' ? '0' : code[3] + 1);
                shownAt = now;
                if (--detail == 0) {
                    state = SH01B_STATE_FAILED;
                    detail = SH01B_FAIL_CODE;
                }
            } else if (r.image_len == 0 || r.image_len > SH01B_APP_MAX) {
                state = SH01B_STATE_FAILED;
                detail = SH01B_FAIL_HEADER;
            } else {
                state = SH01B_STATE_RECEIVING;
                imageLen = r.image_len;
                imageCrc = r.image_crc;
                want = 0;
            }
        } else if (r.type == SH01B_REPLY_DATA && state == SH01B_STATE_RECEIVING && r.offset == want) {
            memcpy(&flash[want], r.data, SH01B_CHUNK);
            want = static_cast<uint16_t>(want + SH01B_CHUNK);
            if (want >= imageLen) {
                const bool ok = sh01b_crc32(0, flash, imageLen) == imageCrc;
                state = ok ? SH01B_STATE_DONE : SH01B_STATE_FAILED;
                detail = ok ? 0 : SH01B_FAIL_CRC;
            }
        }
    }

    void reboot(uint16_t newSession, uint32_t now) {
        *this = Bootloader();
        session = newSession;
        showCode("0815", now);
    }
};

struct Rig {
    DryerLink link;
    DryerUpdate update;
    Bootloader boot;
    uint32_t now = 10000;  // the first code has been shown for long enough
    uint8_t steady[SH01B_REPLY_LEN]{};

    Rig() { update.setImage(image()); }

    // What the link task does after every frame and timer tick.
    void linkStep() {
        link.tick(now);
        update.tick(link, now);
        if (!update.present(now))
            return;
        update.replyFrame(steady);
    }

    // One bootloader poll: write a status, read a reply.
    void exchange() {
        now += SH01B_POLL_DATA_MS;
        uint8_t raw[SH01B_STATUS_LEN];
        boot.status(raw);
        boot.reply(steady, now);
        TEST_ASSERT_TRUE(update.receive(raw, sizeof raw, now));
        linkStep();
    }

    void exchanges(int n) {
        for (int i = 0; i < n; ++i)
            exchange();
    }

    void appStatus(uint8_t ackSeq = 0, uint8_t ackResult = SH01R_RES_NONE, uint8_t fwMinor = 1) {
        sh01r_status_t s{};
        s.boot_id = 0xBEEF;
        s.fw_major = 1;
        s.fw_minor = fwMinor;
        s.state = SH01R_STATE_STANDBY;
        s.ack_seq = ackSeq;
        s.ack_result = ackResult;
        uint8_t raw[SH01R_STATUS_LEN];
        sh01r_status_pack(&s, raw);
        if (link.receive(raw, sizeof raw, now))
            update.appRunning(link.status());
        linkStep();
    }

    // Button press, acked by the app.
    void request(uint8_t ackResult = SH01R_RES_OK) {
        appStatus();
        update.start(link, now);
        now += 500;
        appStatus(1, ackResult);  // the first command has seq 1
    }

    const char *text() {
        static char out[80];
        update.describe(out, sizeof out);
        return out;
    }
};

static void test_happy_path_flashes_the_image() {
    Rig rig;
    rig.request();
    TEST_ASSERT_EQUAL_STRING("waiting for dryer", rig.text());
    TEST_ASSERT_TRUE(rig.update.busy(rig.now));

    rig.exchanges(3);
    TEST_ASSERT_TRUE(rig.update.present(rig.now));
    TEST_ASSERT_EQUAL_STRING("enter the code shown on the dryer (3 tries left)", rig.text());
    TEST_ASSERT_TRUE(rig.update.submitCode("4711", rig.now));
    rig.linkStep();  // the link task picks it up before the next poll

    bool sawProgress = false;
    for (int i = 0; i < 1000 && rig.boot.state != SH01B_STATE_DONE; ++i) {
        rig.exchange();
        sawProgress |= strcmp(rig.text(), "flashing 51%") == 0;  // 512 of 1000 bytes
    }
    rig.exchange();
    TEST_ASSERT_TRUE(sawProgress);
    TEST_ASSERT_EQUAL_UINT(1, rig.boot.codesCounted);
    TEST_ASSERT_EQUAL_UINT16(kLen, rig.boot.imageLen);
    TEST_ASSERT_EQUAL_HEX32(sh01b_crc32(0, imageBytes, kLen), rig.boot.imageCrc);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(imageBytes, rig.boot.flash, kLen);
    for (uint16_t at = kLen; at < 1008; ++at)  // the last chunk's padding
        TEST_ASSERT_EQUAL_HEX8(0xFF, rig.boot.flash[at]);
    TEST_ASSERT_EQUAL_STRING("done, now 1.1", rig.text());

    // The app starts: commands are allowed again, and the result stays.
    rig.appStatus();
    TEST_ASSERT_FALSE(rig.update.busy(rig.now));
    TEST_ASSERT_EQUAL_STRING("done, now 1.1", rig.text());
}

static void test_wrong_code_costs_one_try_then_right_code_works() {
    Rig rig;
    rig.exchanges(2);  // recovery: the bootloader runs without a request
    TEST_ASSERT_TRUE(rig.update.submitCode("1111", rig.now));
    rig.linkStep();
    rig.exchanges(50);
    // Offered once more before the bridge saw the verdict, ignored as the
    // guess just refused; then never again.
    TEST_ASSERT_EQUAL_UINT(2, rig.boot.codesSeen);
    TEST_ASSERT_EQUAL_UINT(1, rig.boot.codesCounted);
    TEST_ASSERT_EQUAL_UINT8(2, rig.boot.detail);
    TEST_ASSERT_EQUAL_STRING("wrong code, enter the code shown on the dryer (2 tries left)", rig.text());

    // Typed within 3 s of the new code: offered until it counts.
    TEST_ASSERT_TRUE(rig.update.submitCode(rig.boot.code, rig.now));
    rig.linkStep();
    for (int i = 0; i < 2000 && rig.boot.state == SH01B_STATE_WAIT_CODE; ++i)
        rig.exchange();
    TEST_ASSERT_EQUAL_UINT(2, rig.boot.codesCounted);
    TEST_ASSERT_EQUAL_UINT8(SH01B_STATE_RECEIVING, rig.boot.state);
    rig.exchange();  // the status that tells the bridge
    TEST_ASSERT_TRUE(rig.update.phase() == UpdatePhase::Sending);
}

static void test_codes_that_must_not_be_sent() {
    const struct {
        const char *name;
        const char *code;
        bool promptMovesOn;  // a new code shows before the link task runs
        bool accepted;
    } cases[] = {
        {"letters", "12a4", false, false},
        {"short", "123", false, false},
        {"long", "12345", false, false},
        {"typed for a prompt that has moved on", "4711", true, true},
    };
    for (const auto &c : cases) {
        Rig rig;
        rig.exchanges(2);
        TEST_ASSERT_EQUAL_MESSAGE(c.accepted, rig.update.submitCode(c.code, rig.now), c.name);
        if (c.promptMovesOn) {
            rig.boot.showCode("4712", rig.now);
            rig.boot.detail = 2;
            rig.exchange();
        }
        rig.exchanges(20);
        TEST_ASSERT_EQUAL_UINT_MESSAGE(0, rig.boot.codesSeen, c.name);
    }
}

static void test_session_change_mid_transfer_starts_over() {
    Rig rig;
    rig.exchanges(2);
    rig.update.submitCode("4711", rig.now);
    rig.linkStep();
    rig.exchanges(40);
    TEST_ASSERT_TRUE(rig.update.phase() == UpdatePhase::Sending);

    rig.boot.reboot(0x5678, rig.now);  // e.g. a power cut: a new session and code
    rig.exchanges(3);
    TEST_ASSERT_EQUAL_STRING("enter the code shown on the dryer (3 tries left)", rig.text());
    TEST_ASSERT_TRUE(rig.update.submitCode("0815", rig.now));
    rig.linkStep();
    for (int i = 0; i < 3000 && rig.boot.state != SH01B_STATE_DONE; ++i)
        rig.exchange();
    TEST_ASSERT_EQUAL_UINT8(SH01B_STATE_DONE, rig.boot.state);
    TEST_ASSERT_EQUAL_UINT(1, rig.boot.codesCounted);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(imageBytes, rig.boot.flash, kLen);
}

static void test_bootloader_failures_in_words() {
    const struct {
        uint8_t reason;
        const char *expect;
    } cases[] = {
        {SH01B_FAIL_CODE, "failed: wrong code too many times, power-cycle the dryer to try again"},
        {SH01B_FAIL_TIMEOUT, "failed: timed out"},
        {SH01B_FAIL_HEADER, "failed: dryer rejected the image"},
        {SH01B_FAIL_FLASH, "failed: flash error"},
        {SH01B_FAIL_CRC, "failed: image check (CRC) failed"},
        {SH01B_FAIL_ABORTED, "failed: cancelled"},
        {SH01B_FAIL_ENTROPY, "failed: dryer could not make a random code"},
        {99, "failed"},
    };
    for (const auto &c : cases) {
        Rig rig;
        rig.exchanges(2);
        rig.boot.state = SH01B_STATE_FAILED;
        rig.boot.detail = c.reason;
        rig.exchange();
        TEST_ASSERT_EQUAL_STRING(c.expect, rig.text());
    }
}

static void test_request_outcomes() {
    const struct {
        const char *name;
        uint8_t ackResult;
        uint32_t waitMs;  // after the ack, with no bootloader frame
        const char *expect;
    } cases[] = {
        {"drying", SH01R_RES_BAD_STATE, 0, "refused: dryer is drying"},
        {"fault", SH01R_RES_FAULT, 0, "refused: dryer has a fault"},
        {"old firmware", SH01R_RES_BAD_OP, 0, "refused: dryer firmware can't update"},
        {"locked out", SH01R_RES_LOCKED, 0, "refused: too many wrong codes, power-cycle the dryer to try again"},
        {"acked, still rebooting", SH01R_RES_OK, DryerUpdate::kEnterTimeoutMs - 1000, "waiting for dryer"},
        {"acked, never shows up", SH01R_RES_OK, DryerUpdate::kEnterTimeoutMs, "failed: dryer did not enter update mode"},
    };
    for (const auto &c : cases) {
        Rig rig;
        rig.request(c.ackResult);
        rig.now += c.waitMs;
        rig.linkStep();
        TEST_ASSERT_EQUAL_STRING_MESSAGE(c.expect, rig.text(), c.name);
    }

    Rig offline;
    offline.update.start(offline.link, offline.now);
    TEST_ASSERT_EQUAL_STRING("refused: dryer offline", offline.text());
}

static void test_contact_lost_mid_transfer() {
    // The bridge misses the rest of the transfer, DONE included.
    const struct {
        const char *name;
        uint32_t silentMs;  // then the app's status frame, unless appMinor is 0xFF
        uint8_t appMinor;   // the bundled image is 1.1
        const char *expect;
    } cases[] = {
        {"no app", DryerUpdate::kPresentMs, 0xFF, "failed: lost contact with the dryer"},
        {"app runs the bundled version", DryerUpdate::kPresentMs, 1, "done, now 1.1"},
        {"app back within kPresentMs", 500, 1, "done, now 1.1"},
        {"app runs another version", DryerUpdate::kPresentMs, 0, "failed: lost contact with the dryer"},
    };
    for (const auto &c : cases) {
        Rig rig;
        rig.exchanges(2);
        rig.update.submitCode("4711", rig.now);
        rig.linkStep();
        rig.exchanges(40);
        TEST_ASSERT_TRUE(rig.update.phase() == UpdatePhase::Sending);
        rig.now += c.silentMs;
        rig.linkStep();
        if (c.appMinor != 0xFF)
            rig.appStatus(0, SH01R_RES_NONE, c.appMinor);
        TEST_ASSERT_FALSE(rig.update.present(rig.now));
        TEST_ASSERT_EQUAL_STRING_MESSAGE(c.expect, rig.text(), c.name);
    }
}

static void test_cancel() {
    // Mid-transfer: ABORT until the bootloader reports it.
    Rig rig;
    rig.exchanges(2);
    rig.update.submitCode("4711", rig.now);
    rig.linkStep();
    rig.exchanges(40);
    rig.update.cancel(rig.now);
    rig.exchanges(3);
    TEST_ASSERT_EQUAL_UINT8(SH01B_FAIL_ABORTED, rig.boot.detail);
    TEST_ASSERT_EQUAL_STRING("failed: cancelled", rig.text());

    // Before the bootloader shows up: its session gets ABORT when it does.
    Rig early;
    early.request();
    early.update.cancel(early.now);
    TEST_ASSERT_EQUAL_STRING("failed: cancelled", early.text());
    early.exchanges(3);
    TEST_ASSERT_EQUAL_UINT8(SH01B_STATE_FAILED, early.boot.state);
    TEST_ASSERT_EQUAL_UINT8(SH01B_FAIL_ABORTED, early.boot.detail);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_happy_path_flashes_the_image);
    RUN_TEST(test_wrong_code_costs_one_try_then_right_code_works);
    RUN_TEST(test_codes_that_must_not_be_sent);
    RUN_TEST(test_session_change_mid_transfer_starts_over);
    RUN_TEST(test_bootloader_failures_in_words);
    RUN_TEST(test_request_outcomes);
    RUN_TEST(test_contact_lost_mid_transfer);
    RUN_TEST(test_cancel);
    return UNITY_END();
}
