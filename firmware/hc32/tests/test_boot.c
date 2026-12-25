/* Bootloader core end to end: real boot.c against a fake Flash, a fake bridge
 * that offers its image, and a fake person who presses keys at the prompt. */
#include "boot.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
static const char *scene = "";
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        ++checks;                                                                                  \
        if (!(x)) {                                                                                \
            fprintf(stderr, "FAIL boot:%u [%s] %s\n", __LINE__, scene, #x);                       \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

#define FLASH_BYTES 0x8000u
#define WRITABLE_END 0x7000u
static uint8_t flash[FLASH_BYTES], untouchable[FLASH_BYTES];
static uint32_t now, rng, flash_ops, power_left;
static bool power_cut;

/* ---- Fake Flash: refuses, and fails the test on, anything outside the app and record ---- */
static bool powered(void) {
    ++flash_ops;
    if (!power_left)
        power_cut = true;
    else
        --power_left;
    return !power_cut;
}
uint32_t boot_port_read32(uint32_t a) {
    uint32_t v;
    CHECK(a % 4u == 0u && a < FLASH_BYTES);
    memcpy(&v, &flash[a], 4u);
    return v;
}
bool boot_port_erase(uint32_t page) {
    CHECK(page >= SH01B_APP_BASE && page < WRITABLE_END && page % SH01B_PAGE_BYTES == 0u);
    if (powered())
        memset(&flash[page], 0xFF, SH01B_PAGE_BYTES);
    return true;
}
bool boot_port_program(uint32_t a, uint32_t word) {
    uint32_t old = boot_port_read32(a);
    CHECK(a >= SH01B_APP_BASE && a < WRITABLE_END && (old & word) == word);
    if (powered())
        memcpy(&flash[a], &word, 4u);
    return true;
}
static uint32_t random32(void) {
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}
uint16_t boot_port_session(void) { return (uint16_t)(random32() | 1u); }
void boot_port_busy(void) {}

/* ---- Fake person: presses, timed from when the prompt appears ---- */
typedef struct {
    boot_keys_t key; /* BOOT_KEY_NONE: no press */
    uint32_t at, ms;
} press_t;
#define M_KEY(at, ms) {BOOT_KEY_M, at, ms}
#define POWER_KEY(at, ms) {BOOT_KEY_OTHER, at, ms} /* the up key reads the same */
#define FOREVER UINT32_MAX

typedef struct {
    const char *name;
    bool installed;     /* a valid app is there before the update */
    press_t press[2];
    unsigned lost_after; /* exchanges before the bridge vanishes; 0 = never */
    uint32_t stall_ms;   /* while asking: every other exchange takes this long, not EXCHANGE_MS */
    uint32_t stall_at;   /* with stall_ms: only the first exchange from this long after the prompt */
    bool no_offer;      /* the bridge offers no image */
    bool late_offer;    /* no offer until the exchange after M is first seen held for 2 s */
    bool bad_session;   /* every reply carries a stale session */
    bool reorder;       /* every 5th DATA reply is for the wrong offset */
    bool abort;         /* the bridge sends ABORT */
    uint16_t len;       /* offered and sent image length */
    uint32_t crc_xor;   /* corrupts the offered CRC */
    bool foreign;       /* the image is no SmartSovol app */
    unsigned stop_after; /* DATA replies before the bridge goes quiet; 0 = never */
    /* expected */
    boot_next_t outcome; /* BOOT_STAY: still in recovery when the test gives up */
    uint8_t fail;        /* sh01b_fail_t of the FAILED report, 0 when DONE */
    bool new_app;
    uint32_t not_before; /* new_app: approved no sooner after the prompt */
} scenario_t;

static const scenario_t *sc;
static uint32_t prompt_at, approved_at, m_read_down_at;
static bool done_shown, failed_shown, m_read_down;

boot_keys_t boot_port_key(void) {
    boot_keys_t keys = BOOT_KEY_NONE;
    for (unsigned i = 0u; i < 2u; ++i) {
        const press_t *p = &sc->press[i];
        if (now - prompt_at >= p->at && now - prompt_at - p->at < p->ms)
            keys |= p->key;
    }
    if (!m_read_down)
        m_read_down_at = now;
    m_read_down = keys & BOOT_KEY_M;
    return keys;
}
void boot_port_show_prompt(void) { prompt_at = now; }
void boot_port_show_progress(uint8_t percent) {
    CHECK(percent < 100u);
    if (!percent)
        approved_at = now - prompt_at;
}
void boot_port_show_result(sh01b_fail_t fail) {
    done_shown |= fail == SH01B_FAIL_NONE;
    failed_shown |= fail != SH01B_FAIL_NONE;
}

/* ---- Fake bridge ----
 * An exchange takes about 110 ms on the chip (docs/UPDATE.md "Key sampling"),
 * so with SH01B_POLL_IDLE_MS the keys are read about every 130 ms. */
#define EXCHANGE_MS 110u
static uint8_t image[SH01B_APP_MAX], old_image[3000];
static unsigned data_sent, exchanges;
static uint8_t fail_seen;
static bool done_seen, recovered, stalled, offering;

static void make_image(uint8_t *p, uint32_t len, bool app) {
    for (uint32_t i = 0u; i < len; ++i)
        p[i] = (uint8_t)random32();
    if (!app)
        return;
    sh01b_put32(p, SH01B_RAM_KEPT);
    sh01b_put32(p + 4u, SH01B_APP_BASE + 0x101u);
    sh01b_put32(p + SH01B_INFO_OFFSET, SH01B_INFO_MAGIC);
}
static void install(const uint8_t *p, uint32_t len) {
    memcpy(&flash[SH01B_APP_BASE], p, len);
    sh01b_put32(&flash[SH01B_RECORD_BASE], SH01B_RECORD_MAGIC);
    sh01b_put32(&flash[SH01B_RECORD_BASE + 4u], len);
    sh01b_put32(&flash[SH01B_RECORD_BASE + 8u], sh01b_crc32(0u, p, len));
    sh01b_put32(&flash[SH01B_RECORD_BASE + 12u], ~SH01B_RECORD_MAGIC);
}

bool boot_port_exchange(const uint8_t out[SH01B_STATUS_LEN], uint8_t in[SH01B_REPLY_LEN]) {
    sh01b_status_t s;
    sh01b_reply_t r = {0};
    CHECK(sh01b_status_unpack(out, &s));
    CHECK(s.session && s.boot_major == 2u && s.boot_minor == 0u);
    CHECK(((s.flags & SH01B_FLAG_APP_VALID) != 0u) == boot_app_valid());
    recovered |= s.state == SH01B_STATE_WAIT_CONFIRM && fail_seen;
    bool stall = false, offer = !sc->no_offer;
    if (s.state == SH01B_STATE_WAIT_CONFIRM) {
        ++exchanges;
        stall = sc->stall_at ? !stalled && now - prompt_at >= sc->stall_at : exchanges % 2u;
        stalled |= stall;
        if (sc->late_offer && !offering) {
            offering = m_read_down && now - m_read_down_at >= SH01B_HOLD_MS; /* from the next one */
            offer = false;
        }
    }
    now += stall && sc->stall_ms ? sc->stall_ms : EXCHANGE_MS;
    r.session_echo = sc->bad_session ? (uint16_t)(s.session ^ 1u) : s.session;
    switch (s.state) {
    case SH01B_STATE_WAIT_CONFIRM:
        CHECK(s.detail == 0u && s.image_len == 0u);
        if (sc->abort) {
            r.type = SH01B_REPLY_ABORT;
        } else if (offer) {
            r.type = SH01B_REPLY_HEADER;
            r.image_len = sc->len;
            if (sc->len <= SH01B_APP_MAX)
                r.image_crc = sh01b_crc32(0u, image, sc->len) ^ sc->crc_xor;
        }
        break;
    case SH01B_STATE_RECEIVING:
        CHECK(s.image_len == sc->len && s.want_offset % SH01B_CHUNK == 0u);
        if (sc->stop_after && data_sent >= sc->stop_after)
            break;
        r.type = SH01B_REPLY_DATA;
        r.offset = (uint16_t)(s.want_offset + (sc->reorder && data_sent % 5u == 4u ? 16u : 0u));
        for (unsigned i = 0u; i < SH01B_CHUNK; ++i)
            r.data[i] = r.offset + i < sc->len ? image[r.offset + i] : 0xFFu;
        ++data_sent;
        break;
    case SH01B_STATE_DONE:
        done_seen = true;
        break;
    case SH01B_STATE_FAILED:
        fail_seen = s.detail;
        break;
    default:
        CHECK(false);
    }
    sh01b_reply_pack(&r, in);
    return !sc->lost_after || exchanges <= sc->lost_after; /* the status still arrives */
}

static void reset_world(const scenario_t *s, uint32_t seed) {
    sc = s;
    scene = s->name;
    rng = seed;
    now = 1000u;
    memset(flash, 0xFF, sizeof flash);
    for (uint32_t a = 0u; a < SH01B_APP_BASE; ++a)
        flash[a] = (uint8_t)(a * 7u);
    for (uint32_t a = WRITABLE_END; a < FLASH_BYTES; ++a)
        flash[a] = (uint8_t)(a * 13u);
    make_image(old_image, sizeof old_image, true);
    if (s->installed)
        install(old_image, sizeof old_image);
    make_image(image, sizeof image, !s->foreign);
    memcpy(untouchable, flash, sizeof flash);
    done_shown = failed_shown = done_seen = recovered = power_cut = stalled = offering = m_read_down = false;
    data_sent = exchanges = approved_at = 0u;
    fail_seen = 0u;
    flash_ops = 0u;
    power_left = UINT32_MAX;
}

/* One boot: until the app starts, the power is cut, or 400 s pass. */
static boot_next_t run(void) {
    boot_t b;
    const uint32_t end = now + 400000u;
    boot_begin(&b, now);
    while ((int32_t)(now - end) < 0 && !power_cut) {
        if (boot_step(&b, now) == BOOT_START_APP)
            return BOOT_START_APP;
        now += boot_poll_ms(&b);
    }
    return BOOT_STAY;
}

static void check_untouched_outside(void) {
    CHECK(memcmp(flash, untouchable, SH01B_APP_BASE) == 0);
    CHECK(memcmp(&flash[WRITABLE_END], &untouchable[WRITABLE_END], FLASH_BYTES - WRITABLE_END) == 0);
}

#define HOLD M_KEY(3000u, 2500u)
static void scenarios(void) {
    static const scenario_t rows[] = {
        /* Approval at the dryer: keys are read every 130 ms, so a hold is seen
         * to last 2 s within 2.26 s of pressing */
        {"hold M", true, {HOLD}, .len = 1001, .outcome = BOOT_START_APP, .new_app = true},
        {"hold M 2.3 s", true, {M_KEY(3000u, 2300u)}, .len = 1001, .outcome = BOOT_START_APP, .new_app = true},
        {"hold M 1.99 s", true, {M_KEY(3000u, 1990u)}, .len = 1001, .outcome = BOOT_START_APP,
         .fail = SH01B_FAIL_TIMEOUT},
        /* The release is seen on a read: the second press starts over */
        {"two presses, 210 ms apart", true, {M_KEY(3000u, 920u), M_KEY(4130u, 1170u)}, .len = 1001,
         .outcome = BOOT_START_APP, .fail = SH01B_FAIL_TIMEOUT},
        /* A completed hold is spent whether or not an offer came with it */
        {"offer only after the hold completes", true, {M_KEY(3000u, 6000u)}, .late_offer = true, .len = 1001,
         .outcome = BOOT_START_APP, .fail = SH01B_FAIL_TIMEOUT},
        {"late offer, then release and hold again", true, {M_KEY(3000u, 4000u), M_KEY(7500u, 2500u)},
         .late_offer = true, .len = 1001, .outcome = BOOT_START_APP, .new_app = true, .not_before = 9500u},
        {"M held since before the prompt", true, {M_KEY(0u, FOREVER)}, .len = 1001, .outcome = BOOT_START_APP,
         .fail = SH01B_FAIL_TIMEOUT},
        {"no app: M held since before, power tapped", false, {M_KEY(0u, FOREVER), POWER_KEY(3000u, 200u)},
         .len = 1001, .outcome = BOOT_STAY, .fail = SH01B_FAIL_TIMEOUT},
        /* Seen up on one read only: not the 50 ms a release needs */
        {"no app: M held since before, let go between reads", false, {M_KEY(0u, 3050u), M_KEY(3150u, FOREVER)},
         .len = 1001, .outcome = BOOT_STAY, .fail = SH01B_FAIL_TIMEOUT},
        {"nobody at the dryer", true, {{0}}, .len = 1001, .outcome = BOOT_START_APP, .fail = SH01B_FAIL_TIMEOUT},
        {"power key cancels", true, {POWER_KEY(3000u, 200u)}, .len = 1001, .outcome = BOOT_START_APP,
         .fail = SH01B_FAIL_ABORTED},
        {"power key during the hold cancels", true, {HOLD, POWER_KEY(4000u, 200u)}, .len = 1001,
         .outcome = BOOT_START_APP, .fail = SH01B_FAIL_ABORTED},
        {"no app: power key waits on, then hold M", false, {POWER_KEY(1000u, 500u), HOLD}, .len = 1001,
         .outcome = BOOT_START_APP, .new_app = true},
        {"power key ignored during the transfer", true, {HOLD, POWER_KEY(6000u, 500u)}, .len = SH01B_APP_MAX,
         .outcome = BOOT_START_APP, .new_app = true},
        /* Reads 290 ms apart, just under the gap limit, still time the hold */
        {"slow bus, hold M", true, {M_KEY(3000u, 3000u)}, .stall_ms = 270u, .len = 1001, .outcome = BOOT_START_APP,
         .new_app = true},
        /* Reads at 420k and 420k + 290 ms: pressed just after one, the hold
         * counts from the next, so 2.2 s of pressing is seen as 1.81 s */
        {"slow bus: the hold counts from when M is read", true, {M_KEY(3361u, 2200u)}, .stall_ms = 270u,
         .len = 1001, .outcome = BOOT_START_APP, .fail = SH01B_FAIL_TIMEOUT},
        /* Reads 310 ms apart, just over the gap limit */
        {"stalled bus spends the hold", true, {M_KEY(3000u, 3000u)}, .stall_ms = 290u, .len = 1001,
         .outcome = BOOT_START_APP, .fail = SH01B_FAIL_TIMEOUT},
        /* One 420 ms gap: holding on approves nothing, a new hold does */
        {"one stall mid-hold, then release and hold again", true, {M_KEY(3000u, 6000u), M_KEY(9500u, 2500u)},
         .stall_ms = 400u, .stall_at = 4000u, .len = 1001, .outcome = BOOT_START_APP, .new_app = true,
         .not_before = 11500u},
        {"bridge gone before the hold ends", true, {HOLD}, .lost_after = 30u, .len = 1001,
         .outcome = BOOT_START_APP, .fail = SH01B_FAIL_TIMEOUT},
        /* The bridge */
        {"largest image", true, {HOLD}, .len = SH01B_APP_MAX, .outcome = BOOT_START_APP, .new_app = true},
        {"recovery install", false, {HOLD}, .len = 4096, .outcome = BOOT_START_APP, .new_app = true},
        {"nothing offered", true, {HOLD}, .no_offer = true, .len = 1001, .outcome = BOOT_START_APP,
         .fail = SH01B_FAIL_TIMEOUT},
        {"stale session ignored", true, {HOLD}, .bad_session = true, .len = 1001, .outcome = BOOT_START_APP,
         .fail = SH01B_FAIL_TIMEOUT},
        {"bridge aborts", true, {HOLD}, .abort = true, .len = 1001, .outcome = BOOT_START_APP,
         .fail = SH01B_FAIL_ABORTED},
        {"out of order chunks", true, {HOLD}, .reorder = true, .len = 1001, .outcome = BOOT_START_APP,
         .new_app = true},
        /* Not an offer: the hold is spent, the record and the app stay as they are */
        {"too long", true, {HOLD}, .len = SH01B_APP_MAX + 1u, .outcome = BOOT_START_APP, .fail = SH01B_FAIL_TIMEOUT},
        {"empty offer", true, {HOLD}, .len = 0u, .outcome = BOOT_START_APP, .fail = SH01B_FAIL_TIMEOUT},
        {"crc mismatch", true, {HOLD}, .len = 1001, .crc_xor = 1u, .outcome = BOOT_STAY, .fail = SH01B_FAIL_CRC},
        {"not a SmartSovol app", true, {HOLD}, .len = 1001, .foreign = true, .outcome = BOOT_STAY,
         .fail = SH01B_FAIL_HEADER},
        {"bridge goes quiet", true, {HOLD}, .len = 1001, .stop_after = 20u, .outcome = BOOT_STAY,
         .fail = SH01B_FAIL_TIMEOUT},
    };
    for (unsigned i = 0u; i < sizeof rows / sizeof rows[0]; ++i) {
        const scenario_t *s = &rows[i];
        reset_world(s, 0x1234567u + i);
        CHECK(run() == s->outcome);
        check_untouched_outside();
        CHECK(fail_seen == s->fail && failed_shown == (s->fail != 0u));
        CHECK(done_seen == s->new_app && done_shown == s->new_app);
        if (s->new_app) {
            CHECK(boot_app_valid() && approved_at >= s->not_before);
            CHECK(memcmp(&flash[SH01B_APP_BASE], image, s->len) == 0);
        } else if (s->outcome == BOOT_START_APP) {
            /* Refused before the record was touched: the old app runs on. */
            CHECK(memcmp(flash, untouchable, FLASH_BYTES) == 0);
        } else {
            /* Recovery: no app, and the prompt again. */
            CHECK(!boot_app_valid() && recovered);
        }
    }
}

/* Cut the power before each Flash operation of an update: the next boot finds
 * either the old app (record untouched) or the complete new one, else it
 * stays in update mode. */
static void power_cuts(void) {
    static const scenario_t update = {"power cut", true, {HOLD}, .len = 1001, .outcome = BOOT_START_APP,
                                      .new_app = true};
    reset_world(&update, 99u);
    CHECK(run() == BOOT_START_APP);
    const uint32_t total = flash_ops;
    CHECK(total > 4u);
    for (uint32_t cut = 0u; cut <= total; ++cut) {
        reset_world(&update, 99u);
        power_left = cut;
        run();
        check_untouched_outside();
        const bool old_app = memcmp(&flash[SH01B_APP_BASE], old_image, sizeof old_image) == 0;
        const bool new_app = memcmp(&flash[SH01B_APP_BASE], image, update.len) == 0;
        CHECK(boot_app_valid() == (cut == 0u || cut == total));
        CHECK(!boot_app_valid() || (cut == 0u ? old_app : new_app));
        /* The next boot: no valid app means update mode, asking again. */
        boot_t b;
        boot_begin(&b, now);
        CHECK(((b.status.flags & SH01B_FLAG_APP_VALID) != 0u) == (cut == 0u || cut == total));
        CHECK(b.status.state == SH01B_STATE_WAIT_CONFIRM && prompt_at == now);
    }
}

int main(void) {
    scenarios();
    power_cuts();
    printf("boot: M-hold approval, transfer, verify, commit, recovery, power cuts: %u checks passed\n",
           checks);
    return 0;
}
