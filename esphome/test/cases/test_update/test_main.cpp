// DryerUpdate against the real HC32 bootloader core (firmware/hc32/boot/boot.c,
// built in by boot_core.c) on a fake board: Flash, keys, clock and bus.
// The bus behaves like DryerBus with the link task: the dryer reads right
// after it writes, so it gets the frame loaded after its previous status
// (one exchange of lag).
#include <stdio.h>
#include <string.h>
#include <unity.h>

extern "C" {
#include "boot.h"
}
#include "dryer_update.h"

void setUp() {}
void tearDown() {}

static const uint16_t kLen = 1000;  // not a multiple of 16: the last chunk is padded
static const uint16_t kChunks = (kLen + SH01B_CHUNK - 1) / SH01B_CHUNK;
static uint8_t imageBytes[kLen], oldApp[600];

// A SmartSovol app as the bootloader checks it: stack, reset vector, info.
static void makeApp(uint8_t *p, uint16_t len, uint8_t seed) {
    for (uint16_t i = 0; i < len; ++i)
        p[i] = static_cast<uint8_t>(i * 7 + seed);
    sh01b_put32(p, SH01B_RAM_KEPT);
    sh01b_put32(p + 4, SH01B_APP_BASE + 0x101u);
    sh01b_put32(p + SH01B_INFO_OFFSET, SH01B_INFO_MAGIC);
}

static FirmwareImage image() {
    makeApp(imageBytes, kLen, 3);
    return {imageBytes, kLen, sh01b_crc32(0, imageBytes, kLen), 1, 1};
}

// ---- The bootloader's board ----
static uint8_t flash[0x8000];
static uint16_t session;
static boot_keys_t key;  // what the person at the dryer holds
static uint8_t loaded[SH01B_REPLY_LEN];  // the frame the bridge has set
static uint8_t lastStatus[SH01B_STATUS_LEN];
static unsigned dropEvery, exchangeCount;  // every Nth reply is lost on the bus

static bool writable(uint32_t a) { return a >= SH01B_APP_BASE && a < 0x7000; }

extern "C" {
uint32_t boot_port_read32(uint32_t a) {
    uint32_t v;
    memcpy(&v, &flash[a], 4);
    return v;
}
bool boot_port_erase(uint32_t page) {
    TEST_ASSERT_TRUE(writable(page));
    memset(&flash[page], 0xFF, SH01B_PAGE_BYTES);
    return true;
}
bool boot_port_program(uint32_t a, uint32_t word) {
    TEST_ASSERT_TRUE(writable(a));
    TEST_ASSERT_EQUAL_HEX32(word, boot_port_read32(a) & word);  // only clears bits
    memcpy(&flash[a], &word, 4);
    return true;
}
bool boot_port_exchange(const uint8_t status[SH01B_STATUS_LEN], uint8_t reply[SH01B_REPLY_LEN]) {
    memcpy(lastStatus, status, SH01B_STATUS_LEN);
    if (dropEvery && ++exchangeCount % dropEvery == 0)
        return false;  // the status arrived, the reply read failed
    memcpy(reply, loaded, SH01B_REPLY_LEN);
    return true;
}
uint16_t boot_port_session(void) { return ++session; }
void boot_port_show_prompt(void) {}
void boot_port_show_progress(uint8_t) {}
void boot_port_show_result(sh01b_fail_t) {}
boot_keys_t boot_port_key(void) { return key; }
void boot_port_busy(void) {}
}

static void installOldApp() {
    makeApp(oldApp, sizeof oldApp, 9);
    memcpy(&flash[SH01B_APP_BASE], oldApp, sizeof oldApp);
    sh01b_put32(&flash[SH01B_RECORD_BASE], SH01B_RECORD_MAGIC);
    sh01b_put32(&flash[SH01B_RECORD_BASE + 4], sizeof oldApp);
    sh01b_put32(&flash[SH01B_RECORD_BASE + 8], sh01b_crc32(0, oldApp, sizeof oldApp));
    sh01b_put32(&flash[SH01B_RECORD_BASE + 12], ~SH01B_RECORD_MAGIC);
}

struct Rig {
    DryerLink link;
    DryerUpdate update;
    boot_t boot{};
    bool inBoot = false;
    bool appStarted = false;
    uint32_t now = 10000;
    unsigned receivingExchanges = 0;

    explicit Rig(bool withOldApp = true) {
        memset(flash, 0xFF, sizeof flash);
        memset(loaded, 0, sizeof loaded);
        key = BOOT_KEY_NONE;
        dropEvery = exchangeCount = 0;
        if (withOldApp)
            installOldApp();
        update.setImage(image());
    }

    // Reset into the bootloader in update mode (requested, or recovery).
    void dryerReboots() {
        boot_begin(&boot, now);
        inBoot = true;
        appStarted = false;
    }

    // What the link task does after every frame and timer tick.
    void linkStep() {
        link.tick(now);
        update.tick(link, now);
        if (update.present(now))
            update.replyFrame(loaded);
        else
            memset(loaded, 0, sizeof loaded);  // a command frame: no reply magic
    }

    // One bootloader poll: write a status, read the loaded reply, act on it.
    void exchange() {
        TEST_ASSERT_TRUE(inBoot);
        now += boot_poll_ms(&boot);
        receivingExchanges += boot.status.state == SH01B_STATE_RECEIVING;
        if (boot_step(&boot, now) == BOOT_START_APP) {
            inBoot = false;
            appStarted = true;
        }
        TEST_ASSERT_TRUE(update.receive(lastStatus, sizeof lastStatus, now));
        linkStep();
    }

    void exchanges(int n) {
        for (int i = 0; i < n && inBoot; ++i)
            exchange();
    }

    // Exchanges until the bootloader's state or detail changes, or the app starts.
    void untilStateChanges() {
        const uint8_t state = boot.status.state, detail = boot.status.detail;
        for (int i = 0; i < 20000 && inBoot && boot.status.state == state && boot.status.detail == detail; ++i)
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

    // The person, hands off long enough for the bootloader to see M released,
    // holds M until the bootloader accepts, then lets go.
    void holdM() {
        key = BOOT_KEY_NONE;
        exchanges(SH01_BOOT_RELEASE_MS / SH01B_POLL_IDLE_MS + 2);  // up on two reads 50 ms apart
        key = BOOT_KEY_M;
        untilStateChanges();
        key = BOOT_KEY_NONE;
    }

    bool imageCommitted() const {
        return boot_app_valid() && memcmp(&flash[SH01B_APP_BASE], imageBytes, kLen) == 0;
    }

    const char *text() {
        static char out[96];
        update.describe(out, sizeof out);
        return out;
    }
};

static void test_happy_path_flashes_the_image() {
    Rig rig;
    rig.request();
    TEST_ASSERT_EQUAL_STRING("waiting for dryer", rig.text());
    TEST_ASSERT_TRUE(rig.update.busy(rig.now));

    rig.dryerReboots();
    rig.exchanges(2);
    TEST_ASSERT_TRUE(rig.update.present(rig.now));
    TEST_ASSERT_EQUAL_STRING("hold M on the dryer until flashing starts (power key cancels)", rig.text());
    rig.holdM();

    bool sawProgress = false;
    for (int i = 0; i < 5000 && rig.inBoot; ++i) {
        rig.exchange();
        sawProgress |= strncmp(rig.text(), "flashing 5", 10) == 0;
    }
    TEST_ASSERT_TRUE(rig.appStarted);
    TEST_ASSERT_TRUE(sawProgress);
    TEST_ASSERT_TRUE(rig.imageCommitted());
    TEST_ASSERT_EQUAL_STRING("done, now 1.1", rig.text());

    // With the one-exchange lag the bridge loads the chunk the bootloader
    // will ask for next, so nearly every exchange delivers one.
    char perChunk[64];
    snprintf(perChunk, sizeof perChunk, "%u exchanges while receiving %u chunks", rig.receivingExchanges,
             kChunks);
    TEST_MESSAGE(perChunk);
    TEST_ASSERT_LESS_OR_EQUAL_UINT(kChunks + 2, rig.receivingExchanges);

    // The app starts: commands are allowed again, and the result stays.
    rig.appStatus();
    TEST_ASSERT_FALSE(rig.update.busy(rig.now));
    TEST_ASSERT_EQUAL_STRING("done, now 1.1", rig.text());
}

static void test_lost_replies_slow_the_transfer_but_not_break_it() {
    Rig rig;
    dropEvery = 7;
    rig.dryerReboots();
    rig.exchanges(2);
    rig.holdM();
    for (int i = 0; i < 5000 && rig.inBoot; ++i)
        rig.exchange();
    TEST_ASSERT_TRUE(rig.imageCommitted());
    TEST_ASSERT_EQUAL_STRING("done, now 1.1", rig.text());
}

static void test_power_cut_mid_transfer_starts_over() {
    Rig rig;
    rig.request();
    rig.dryerReboots();
    rig.exchanges(2);
    rig.holdM();
    rig.exchanges(40);
    TEST_ASSERT_TRUE(rig.update.phase() == UpdatePhase::Sending);

    rig.dryerReboots();  // a new session; no valid app now
    rig.exchanges(3);
    // The card, summary and status, offers no cancel: there is no app to go back to.
    TEST_ASSERT_EQUAL_STRING("hold M on the dryer until flashing starts", rig.text());
    TEST_ASSERT_NULL(strstr(kUpdateSummary, "power"));
    rig.holdM();
    for (int i = 0; i < 5000 && rig.inBoot; ++i)
        rig.exchange();
    TEST_ASSERT_TRUE(rig.imageCommitted());
    TEST_ASSERT_EQUAL_STRING("done, now 1.1", rig.text());
}

static void test_bootloader_failures_in_words() {
    const struct {
        uint8_t reason;
        const char *expect;
    } cases[] = {
        {SH01B_FAIL_TIMEOUT, "failed: timed out"},
        {SH01B_FAIL_HEADER, "failed: dryer rejected the image"},
        {SH01B_FAIL_FLASH, "failed: flash error"},
        {SH01B_FAIL_CRC, "failed: image check (CRC) failed"},
        {SH01B_FAIL_ABORTED, "failed: cancelled"},
        {99, "failed"},
    };
    for (const auto &c : cases) {
        Rig rig;
        rig.dryerReboots();
        rig.exchanges(2);
        rig.boot.status.state = SH01B_STATE_FAILED;
        rig.boot.status.detail = c.reason;
        rig.boot.deadline = rig.now + 1000;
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
        rig.dryerReboots();
        rig.exchanges(2);
        rig.holdM();
        rig.exchanges(20);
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
    rig.dryerReboots();
    rig.exchanges(2);
    rig.holdM();
    rig.exchanges(20);
    rig.update.cancel(rig.now);
    rig.exchanges(3);
    TEST_ASSERT_EQUAL_UINT8(SH01B_STATE_FAILED, rig.boot.status.state);
    TEST_ASSERT_EQUAL_UINT8(SH01B_FAIL_ABORTED, rig.boot.status.detail);
    TEST_ASSERT_EQUAL_STRING("failed: cancelled", rig.text());

    // Before the bootloader shows up: its session gets ABORT when it does.
    Rig early;
    early.request();
    early.update.cancel(early.now);
    TEST_ASSERT_EQUAL_STRING("failed: cancelled", early.text());
    early.dryerReboots();
    early.exchanges(3);
    TEST_ASSERT_EQUAL_UINT8(SH01B_STATE_FAILED, early.boot.status.state);
    TEST_ASSERT_EQUAL_UINT8(SH01B_FAIL_ABORTED, early.boot.status.detail);

    // The power key at the dryer: back to the old app.
    Rig atDryer;
    atDryer.request();
    atDryer.dryerReboots();
    atDryer.exchanges(2);
    key = BOOT_KEY_OTHER;
    atDryer.exchanges(3);
    TEST_ASSERT_EQUAL_STRING("failed: cancelled", atDryer.text());
    atDryer.exchanges(100);
    TEST_ASSERT_TRUE(atDryer.appStarted);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(oldApp, &flash[SH01B_APP_BASE], sizeof oldApp);
}

// A bootloader of another protocol version gets no reply, and the update
// says why instead of waiting for a bootloader that never shows up.
static void test_other_bootloader_version_fails_clearly() {
    Rig rig;
    rig.request();
    sh01b_status_t s{};
    s.session = 7;
    s.state = SH01B_STATE_WAIT_CONFIRM;
    uint8_t raw[SH01B_STATUS_LEN];
    sh01b_status_pack(&s, raw);
    raw[1] = SH01B_PROTO_VERSION - 1;
    raw[SH01B_STATUS_LEN - 1] = sh01b_crc8(raw, SH01B_STATUS_LEN - 1);
    TEST_ASSERT_FALSE(rig.update.receive(raw, sizeof raw, rig.now));
    rig.linkStep();
    TEST_ASSERT_FALSE(rig.update.present(rig.now));
    TEST_ASSERT_EQUAL_STRING("failed: dryer bootloader is another version, reflash it over USB", rig.text());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_happy_path_flashes_the_image);
    RUN_TEST(test_lost_replies_slow_the_transfer_but_not_break_it);
    RUN_TEST(test_power_cut_mid_transfer_starts_over);
    RUN_TEST(test_bootloader_failures_in_words);
    RUN_TEST(test_request_outcomes);
    RUN_TEST(test_contact_lost_mid_transfer);
    RUN_TEST(test_cancel);
    RUN_TEST(test_other_bootloader_version_fails_clearly);
    return UNITY_END();
}
