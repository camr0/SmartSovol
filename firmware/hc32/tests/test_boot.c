/* Bootloader core end to end: real boot.c against a fake Flash and a fake
 * bridge that types what the fake display shows, as the person would. */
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
static bool quiet_noise; /* the noise check fails */
bool boot_port_entropy_ok(void) { return !quiet_noise; }
uint32_t boot_port_random(boot_random_t use) {
    (void)use;
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}
void boot_port_busy(void) {}
static bool key_down;
bool boot_port_key(void) { return key_down; }

/* ---- Fake display and person ---- */
static uint8_t shown[SH01B_CODE_LEN];
static uint32_t shown_at;
static unsigned codes_shown;
static bool typed, done_shown, failed_shown, lock_shown;
void boot_port_show_code(const uint8_t code[SH01B_CODE_LEN]) {
    for (unsigned i = 0u; i < SH01B_CODE_LEN; ++i)
        CHECK(code[i] >= '0' && code[i] <= '9');
    memcpy(shown, code, SH01B_CODE_LEN);
    shown_at = now;
    typed = false;
    ++codes_shown;
}
void boot_port_show_progress(uint8_t percent) { CHECK(percent < 100u); }
void boot_port_show_result(sh01b_fail_t fail) {
    done_shown |= fail == SH01B_FAIL_NONE;
    failed_shown |= fail != SH01B_FAIL_NONE;
    lock_shown |= fail == SH01B_FAIL_CODE;
}

/* ---- Fake kept RAM: the misses survive soft resets (a whole scenario) ---- */
static uint32_t misses;
uint32_t boot_port_misses(void) { return misses; }
void boot_port_set_misses(uint32_t n) { misses = n; }

/* ---- Fake bridge ---- */
typedef struct {
    const char *name;
    bool installed;     /* a valid app is there before the update */
    unsigned wrong;     /* wrong codes typed before the right one */
    uint32_t type_ms;   /* how long after a code appears it is typed */
    bool repeat;        /* the bridge resends its last CODE reply on every exchange */
    bool bad_session;   /* every reply carries a stale session */
    bool reorder;       /* every 5th DATA reply is for the wrong offset */
    bool abort;         /* ABORT instead of a code */
    uint16_t len;       /* announced and sent image length */
    uint32_t crc_xor;   /* corrupts the announced CRC */
    bool foreign;       /* the image is no SmartSovol app */
    unsigned stop_after; /* DATA replies before the bridge goes quiet; 0 = never */
    unsigned round_wrong; /* wrong codes per round, then ABORT (or silence); 0 = no rounds */
    bool round_quiet;     /* end a round with silence until the timeout, not ABORT */
    bool key;             /* a panel key is held throughout */
    bool no_noise;        /* the bootloader's noise check fails */
    /* expected */
    boot_next_t outcome; /* BOOT_STAY: still in recovery when the test gives up */
    uint8_t fail;        /* sh01b_fail_t of the FAILED report, 0 when DONE */
    bool new_app;
    bool locked;         /* locked out before this boot (sets no expectation) */
} scenario_t;

static const scenario_t *sc;
static uint8_t image[SH01B_APP_MAX], old_image[3000];
static sh01b_reply_t last_code;
static bool have_code;
static unsigned wrong_typed, round_typed, data_sent, min_tries;
static uint8_t fail_seen;
static bool done_seen, recovered;

static void make_image(uint8_t *p, uint32_t len, bool app) {
    for (uint32_t i = 0u; i < len; ++i)
        p[i] = (uint8_t)boot_port_random(BOOT_RANDOM_CODE);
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
    CHECK(s.session && s.boot_major == 1u && s.boot_minor == 2u);
    CHECK(((s.flags & SH01B_FLAG_APP_VALID) != 0u) == boot_app_valid());
    recovered |= s.state == SH01B_STATE_WAIT_CODE && fail_seen;
    r.session_echo = sc->bad_session ? (uint16_t)(s.session ^ 1u) : s.session;
    switch (s.state) {
    case SH01B_STATE_WAIT_CODE:
        if (s.detail < min_tries)
            min_tries = s.detail;
        if (sc->abort || (sc->round_wrong && round_typed >= sc->round_wrong && !sc->round_quiet)) {
            r.type = SH01B_REPLY_ABORT;
        } else if (sc->round_wrong && round_typed >= sc->round_wrong) {
            /* silent until the bootloader gives up */
        } else if (!typed && now - shown_at >= sc->type_ms) {
            typed = have_code = true;
            last_code = (sh01b_reply_t){.type = SH01B_REPLY_CODE, .image_len = sc->len,
                                        .image_crc = sh01b_crc32(0u, image, sc->len) ^ sc->crc_xor,
                                        .image_major = 1u, .image_minor = 1u};
            memcpy(last_code.code, shown, SH01B_CODE_LEN);
            if (wrong_typed < sc->wrong) {
                ++wrong_typed;
                ++round_typed;
                last_code.code[0] = (uint8_t)('0' + (shown[0] - '0' + 1) % 10);
            }
            r.type = SH01B_REPLY_CODE;
        } else if (sc->repeat && have_code) {
            r.type = SH01B_REPLY_CODE;
        }
        if (r.type == SH01B_REPLY_CODE) {
            uint16_t session = r.session_echo;
            r = last_code;
            r.session_echo = session;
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
        round_typed = 0u;
        break;
    default:
        CHECK(false);
    }
    sh01b_reply_pack(&r, in);
    return true;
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
    have_code = typed = done_shown = failed_shown = lock_shown = done_seen = recovered = power_cut = false;
    misses = s->locked ? SH01B_CODE_TRIES : 0u;
    key_down = s->key;
    quiet_noise = s->no_noise;
    wrong_typed = round_typed = data_sent = codes_shown = 0u;
    min_tries = SH01B_CODE_TRIES;
    fail_seen = 0u;
    flash_ops = 0u;
    power_left = UINT32_MAX;
}

/* One boot: until the app starts, the power is cut, or 400 s pass. */
static boot_next_t run(void) {
    boot_t b;
    const uint32_t end = now + 400000u;
    round_typed = 0u;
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

static void scenarios(void) {
    static const scenario_t rows[] = {
        /* name, installed, wrong, type_ms, repeat, bad_session, reorder, abort, len, crc_xor,
           foreign, stop_after, round_wrong, round_quiet, key, no_noise, outcome, fail, new_app, locked */
        {"happy path", true, 0, 5000, 0, 0, 0, 0, 1001, 0, 0, 0, 0, 0, 0, 0, BOOT_START_APP, 0, true, false},
        {"largest image", true, 0, 5000, 0, 0, 0, 0, SH01B_APP_MAX, 0, 0, 0, 0, 0, 0, 0, BOOT_START_APP, 0, true, false},
        {"recovery install", false, 0, 5000, 0, 0, 0, 0, 4096, 0, 0, 0, 0, 0, 0, 0, BOOT_START_APP, 0, true, false},
        {"wrong then right", true, 2, 5000, 0, 0, 0, 0, 1001, 0, 0, 0, 0, 0, 0, 0, BOOT_START_APP, 0, true, false},
        {"bridge repeats wrong code", true, 1, 5000, 1, 0, 0, 0, 1001, 0, 0, 0, 0, 0, 0, 0, BOOT_START_APP, 0, true, false},
        {"out of tries", true, 3, 5000, 0, 0, 0, 0, 1001, 0, 0, 0, 0, 0, 0, 0, BOOT_START_APP, SH01B_FAIL_CODE, false, false},
        {"out of tries, no app", false, 99, 5000, 0, 0, 0, 0, 1001, 0, 0, 0, 0, 0, 0, 0, BOOT_STAY, SH01B_FAIL_CODE, false, false},
        {"typed too fast", true, 0, 100, 0, 0, 0, 0, 1001, 0, 0, 0, 0, 0, 0, 0, BOOT_START_APP, SH01B_FAIL_TIMEOUT, false, false},
        {"stale session ignored", true, 0, 5000, 0, 1, 0, 0, 1001, 0, 0, 0, 0, 0, 0, 0, BOOT_START_APP, SH01B_FAIL_TIMEOUT, false, false},
        {"abort", true, 0, 5000, 0, 0, 0, 1, 1001, 0, 0, 0, 0, 0, 0, 0, BOOT_START_APP, SH01B_FAIL_ABORTED, false, false},
        {"out of order chunks", true, 0, 5000, 0, 0, 1, 0, 1001, 0, 0, 0, 0, 0, 0, 0, BOOT_START_APP, 0, true, false},
        {"too long", true, 0, 5000, 0, 0, 0, 0, SH01B_APP_MAX + 1u, 0, 0, 0, 0, 0, 0, 0, BOOT_START_APP, SH01B_FAIL_HEADER, false, false},
        {"crc mismatch", true, 0, 5000, 0, 0, 0, 0, 1001, 1, 0, 0, 0, 0, 0, 0, BOOT_STAY, SH01B_FAIL_CRC, false, false},
        {"not a SmartSovol app", true, 0, 5000, 0, 0, 0, 0, 1001, 0, 1, 0, 0, 0, 0, 0, BOOT_STAY, SH01B_FAIL_HEADER, false, false},
        {"bridge goes quiet", true, 0, 5000, 0, 0, 0, 0, 1001, 0, 0, 20, 0, 0, 0, 0, BOOT_STAY, SH01B_FAIL_TIMEOUT, false, false},
        {"key pressed, app runs on", true, 0, 5000, 0, 0, 0, 0, 1001, 0, 0, 0, 0, 0, 1, 0, BOOT_START_APP, SH01B_FAIL_ABORTED, false, false},
        {"key ignored in recovery", false, 0, 5000, 0, 0, 0, 0, 1001, 0, 0, 0, 0, 0, 1, 0, BOOT_START_APP, 0, true, false},
        {"no noise, app runs on", true, 0, 5000, 0, 0, 0, 0, 1001, 0, 0, 0, 0, 0, 0, 1, BOOT_START_APP, SH01B_FAIL_ENTROPY, false, false},
        {"no noise, no app", false, 0, 5000, 0, 0, 0, 0, 1001, 0, 0, 0, 0, 0, 0, 1, BOOT_STAY, SH01B_FAIL_ENTROPY, false, false},
        {"locked, app runs on", true, 0, 5000, 0, 0, 0, 0, 1001, 0, 0, 0, 0, 0, 0, 0, BOOT_START_APP, SH01B_FAIL_CODE, false, true},
        {"locked, no app", false, 0, 5000, 0, 0, 0, 0, 1001, 0, 0, 0, 0, 0, 0, 0, BOOT_STAY, SH01B_FAIL_CODE, false, true},
    };
    for (unsigned i = 0u; i < sizeof rows / sizeof rows[0]; ++i) {
        const scenario_t *s = &rows[i];
        reset_world(s, 0x1234567u + i);
        CHECK(run() == s->outcome);
        check_untouched_outside();
        CHECK(fail_seen == s->fail && failed_shown == (s->fail != 0u));
        /* Out of tries locks out; only a power cycle (not modelled) unlocks. */
        CHECK(boot_locked() == (s->fail == SH01B_FAIL_CODE) && lock_shown == boot_locked());
        if (s->locked || s->no_noise)
            CHECK(codes_shown == 0u);
        CHECK(done_seen == s->new_app && done_shown == s->new_app);
        CHECK(min_tries == (s->wrong >= SH01B_CODE_TRIES ? 1u : SH01B_CODE_TRIES - s->wrong));
        if (s->new_app) {
            CHECK(boot_app_valid());
            CHECK(memcmp(&flash[SH01B_APP_BASE], image, s->len) == 0);
        } else if (s->outcome == BOOT_START_APP) {
            /* Refused before the record was touched: the old app runs on. */
            CHECK(memcmp(flash, untouchable, FLASH_BYTES) == 0);
        } else {
            /* Recovery: a new code, the tries left, no app. Locked out or
             * no noise: no code. */
            CHECK(!boot_app_valid() && recovered == (!boot_locked() && !s->no_noise));
        }
    }
}

/* Cut the power before each Flash operation of an update: the next boot finds
 * either the old app (record untouched) or the complete new one, else it
 * stays in update mode. */
static void power_cuts(void) {
    static const scenario_t update = {"power cut", true, 0, 5000, 0, 0, 0, 0, 1001, 0, 0, 0, 0, 0, 0, 0,
                                      BOOT_START_APP, 0, true, false};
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
        /* The next boot: no valid app means update mode with a fresh code. */
        boot_t b;
        boot_begin(&b, now);
        CHECK(((b.status.flags & SH01B_FLAG_APP_VALID) != 0u) == (cut == 0u || cut == total));
        CHECK(b.status.state == SH01B_STATE_WAIT_CODE && b.status.detail == SH01B_CODE_TRIES);
    }
}

/* Wrong codes are a budget per power cycle, not per session: a few guesses,
 * then ABORT or silence, and again from the app, still lock after
 * SH01B_CODE_TRIES guesses in all. */
static void guessing_across_sessions(void) {
    static const scenario_t rows[] = {
        {"2 wrong + ABORT, repeat", true, 99, 5000, 0, 0, 0, 0, 1001, 0, 0, 0, 2, false, 0, 0,
         BOOT_START_APP, SH01B_FAIL_CODE, false, false},
        {"2 wrong + ABORT, repeat, no app", false, 99, 5000, 0, 0, 0, 0, 1001, 0, 0, 0, 2, false, 0, 0,
         BOOT_STAY, SH01B_FAIL_CODE, false, false},
        {"2 wrong + timeout, repeat", true, 99, 5000, 0, 0, 0, 0, 1001, 0, 0, 0, 2, true, 0, 0,
         BOOT_START_APP, SH01B_FAIL_CODE, false, false},
        {"2 wrong + timeout, repeat, no app", false, 99, 5000, 0, 0, 0, 0, 1001, 0, 0, 0, 2, true, 0, 0,
         BOOT_STAY, SH01B_FAIL_CODE, false, false},
    };
    for (unsigned i = 0u; i < sizeof rows / sizeof rows[0]; ++i) {
        const scenario_t *s = &rows[i];
        reset_world(s, 0x7654321u + i);
        /* With an app, each round ends in the app, which asks for the
         * bootloader again unless updates are locked (remote.c). */
        unsigned boots = 0u;
        boot_next_t next;
        do
            next = run(), ++boots;
        while (next == BOOT_START_APP && !boot_locked() && boots < 10u);
        CHECK(next == s->outcome);
        CHECK(boot_locked() && lock_shown && fail_seen == SH01B_FAIL_CODE);
        CHECK(wrong_typed == SH01B_CODE_TRIES && misses == SH01B_CODE_TRIES);
        /* The second boot offered only what the first left. */
        CHECK(boots == (s->installed ? 2u : 1u));
        check_untouched_outside();
        /* Any later boot until the power cycle: no code, nothing written. */
        const unsigned codes = codes_shown;
        CHECK(run() == s->outcome && codes_shown == codes && wrong_typed == SH01B_CODE_TRIES);
    }
}

int main(void) {
    scenarios();
    guessing_across_sessions();
    power_cuts();
    printf("boot: code approval, transfer, verify, commit, recovery, power cuts: %u checks passed\n",
           checks);
    return 0;
}
