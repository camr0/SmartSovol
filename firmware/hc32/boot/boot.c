#include "boot.h"

static bool same_code(const uint8_t *a, const uint8_t *b) {
    for (unsigned i = 0u; i < SH01B_CODE_LEN; ++i)
        if (a[i] != b[i])
            return false;
    return true;
}
static bool expired(uint32_t now, uint32_t deadline) { return (int32_t)(now - deadline) >= 0; }

static uint32_t image_crc(uint32_t length) {
    uint32_t crc = 0u;
    for (uint32_t offset = 0u; offset < length; offset += 4u) {
        uint8_t word[4];
        if (offset % SH01B_PAGE_BYTES == 0u)
            boot_port_busy();
        sh01b_put32(word, boot_port_read32(SH01B_APP_BASE + offset));
        crc = sh01b_crc32(crc, word, length - offset < 4u ? length - offset : 4u);
    }
    return crc;
}

bool boot_app_valid(void) {
    uint32_t length = boot_port_read32(SH01B_RECORD_BASE + 4u);
    return boot_port_read32(SH01B_RECORD_BASE) == SH01B_RECORD_MAGIC &&
           boot_port_read32(SH01B_RECORD_BASE + 12u) == ~SH01B_RECORD_MAGIC && length &&
           length <= SH01B_APP_MAX &&
           image_crc(length) == boot_port_read32(SH01B_RECORD_BASE + 8u);
}

/* A SmartSovol app for this bootloader, not some other file someone approved:
 * committing that would leave a reset loop that only ISP can end. */
static bool image_plausible(uint32_t length) {
    uint32_t sp = boot_port_read32(SH01B_APP_BASE), reset = boot_port_read32(SH01B_APP_BASE + 4u);
    return length >= SH01B_INFO_OFFSET + sizeof(sh01b_app_info_t) &&
           boot_port_read32(SH01B_APP_BASE + SH01B_INFO_OFFSET) == SH01B_INFO_MAGIC &&
           sp > 0x20000000u && sp <= SH01B_RAM_KEPT && (reset & 1u) &&
           reset > SH01B_APP_BASE && reset < SH01B_APP_BASE + length;
}

static void new_code(boot_t *b, uint32_t now) {
    for (;;) {
        /* 14 bits, rejecting 10000..16383, keeps every code equally likely. */
        uint32_t r = boot_port_random(BOOT_RANDOM_CODE) & 0x3FFFu;
        if (r >= 10000u)
            continue;
        for (unsigned i = SH01B_CODE_LEN; i--; r /= 10u)
            b->code[i] = (uint8_t)('0' + r % 10u);
        if (!same_code(b->code, b->rejected))
            break;
    }
    b->code_shown_at = now;
    boot_port_show_code(b->code);
}

bool boot_locked(void) { return boot_port_misses() >= SH01B_CODE_TRIES; }

/* Offers what is left of this power cycle's tries; the caller checks some are. */
static void wait_for_code(boot_t *b, uint32_t now) {
    b->status.state = SH01B_STATE_WAIT_CODE;
    b->status.detail = (uint8_t)(SH01B_CODE_TRIES - boot_port_misses());
    b->status.want_offset = 0u;
    b->status.image_len = 0u;
    b->deadline = now + SH01B_CODE_TIMEOUT_MS;
    new_code(b, now);
}

/* DONE or FAILED, judged on what Flash now holds. */
static void finish(boot_t *b, uint32_t now, sh01b_fail_t fail) {
    b->status.flags = boot_app_valid() ? SH01B_FLAG_APP_VALID : 0u;
    if (fail == SH01B_FAIL_NONE && !b->status.flags)
        fail = SH01B_FAIL_FLASH;
    b->status.state = fail == SH01B_FAIL_NONE ? SH01B_STATE_DONE : SH01B_STATE_FAILED;
    b->status.detail = (uint8_t)fail;
    b->deadline = now + SH01_BOOT_REPORT_MS;
    boot_port_show_result(fail);
}

void boot_begin(boot_t *b, uint32_t now) {
    *b = (boot_t){0};
    while (!b->status.session)
        b->status.session = (uint16_t)boot_port_random(BOOT_RANDOM_SESSION);
    b->status.boot_major = SH01_BOOT_MAJOR;
    b->status.boot_minor = SH01_BOOT_MINOR;
    b->status.flags = boot_app_valid() ? SH01B_FLAG_APP_VALID : 0u;
    if (boot_locked())
        finish(b, now, SH01B_FAIL_CODE);
    else if (!boot_port_entropy_ok())
        finish(b, now, SH01B_FAIL_ENTROPY);
    else
        wait_for_code(b, now);
}

/* Right code: the record goes first, so from here on no app is valid until
 * the new one is written, verified and committed. */
static void accept(boot_t *b, const sh01b_reply_t *r, uint32_t now) {
    bool ok;
    if (!r->image_len || r->image_len > SH01B_APP_MAX) {
        finish(b, now, SH01B_FAIL_HEADER);
        return;
    }
    ok = boot_port_erase(SH01B_RECORD_BASE);
    for (uint32_t page = 0u; ok && page < r->image_len; page += SH01B_PAGE_BYTES) {
        boot_port_busy();
        ok = boot_port_erase(SH01B_APP_BASE + page);
    }
    if (!ok) {
        finish(b, now, SH01B_FAIL_FLASH);
        return;
    }
    b->status.flags = 0u;
    b->status.state = SH01B_STATE_RECEIVING;
    b->status.detail = 0u;
    b->status.image_len = r->image_len;
    b->image_crc = r->image_crc;
    b->deadline = now + SH01B_DATA_TIMEOUT_MS;
    boot_port_show_progress(0u);
}

static void code_entered(boot_t *b, const sh01b_reply_t *r, uint32_t now) {
    /* Too early to be typed by someone at the display, or the bridge repeating
     * the guess that was just refused. */
    if (now - b->code_shown_at < SH01_BOOT_CODE_MIN_MS || same_code(r->code, b->rejected))
        return;
    if (same_code(r->code, b->code)) {
        accept(b, r, now);
        return;
    }
    /* Counted before anything else, so no reset or session can undo it. */
    boot_port_set_misses(boot_port_misses() + 1u);
    for (unsigned i = 0u; i < SH01B_CODE_LEN; ++i)
        b->rejected[i] = r->code[i];
    if (boot_locked()) {
        finish(b, now, SH01B_FAIL_CODE);
        return;
    }
    b->status.detail = (uint8_t)(SH01B_CODE_TRIES - boot_port_misses());
    new_code(b, now);
}

static void commit(boot_t *b, uint32_t now) {
    uint32_t length = b->status.image_len;
    if (image_crc(length) != b->image_crc) {
        finish(b, now, SH01B_FAIL_CRC);
        return;
    }
    if (!image_plausible(length)) {
        finish(b, now, SH01B_FAIL_HEADER);
        return;
    }
    bool ok = boot_port_program(SH01B_RECORD_BASE, SH01B_RECORD_MAGIC) &&
              boot_port_program(SH01B_RECORD_BASE + 4u, length) &&
              boot_port_program(SH01B_RECORD_BASE + 8u, b->image_crc) &&
              boot_port_program(SH01B_RECORD_BASE + 12u, ~SH01B_RECORD_MAGIC);
    finish(b, now, ok ? SH01B_FAIL_NONE : SH01B_FAIL_FLASH);
}

static void receive(boot_t *b, const sh01b_reply_t *r, uint32_t now) {
    uint32_t want = b->status.want_offset, length = b->status.image_len;
    if (r->offset != want)
        return; /* the next status asks for want_offset again */
    for (unsigned i = 0u; i < SH01B_CHUNK; i += 4u)
        if (!boot_port_program(SH01B_APP_BASE + want + i, sh01b_get32(&r->data[i]))) {
            finish(b, now, SH01B_FAIL_FLASH);
            return;
        }
    b->status.want_offset = (uint16_t)(want + SH01B_CHUNK);
    b->deadline = now + SH01B_DATA_TIMEOUT_MS;
    if (want + SH01B_CHUNK >= length) {
        commit(b, now);
        return;
    }
    if (want * 100u / length != (want + SH01B_CHUNK) * 100u / length)
        boot_port_show_progress((uint8_t)((want + SH01B_CHUNK) * 100u / length));
}

boot_next_t boot_step(boot_t *b, uint32_t now) {
    uint8_t out[SH01B_STATUS_LEN], in[SH01B_REPLY_LEN];
    sh01b_reply_t r;
    sh01b_status_pack(&b->status, out);
    bool got = boot_port_exchange(out, in) && sh01b_reply_unpack(in, &r) &&
               r.session_echo == b->status.session;
    switch (b->status.state) {
    case SH01B_STATE_WAIT_CODE:
    case SH01B_STATE_RECEIVING:
        if (expired(now, b->deadline))
            finish(b, now, SH01B_FAIL_TIMEOUT);
        /* Someone at the dryer cancels; in recovery there is nothing to go back to. */
        else if ((b->status.flags & SH01B_FLAG_APP_VALID) && boot_port_key())
            finish(b, now, SH01B_FAIL_ABORTED);
        else if (!got)
            break;
        else if (r.type == SH01B_REPLY_ABORT)
            finish(b, now, SH01B_FAIL_ABORTED);
        else if (r.type == SH01B_REPLY_CODE && b->status.state == SH01B_STATE_WAIT_CODE)
            code_entered(b, &r, now);
        else if (r.type == SH01B_REPLY_DATA && b->status.state == SH01B_STATE_RECEIVING)
            receive(b, &r, now);
        break;
    default: /* DONE, FAILED: keep reporting until the deadline */
        if (!expired(now, b->deadline))
            break;
        if (b->status.flags & SH01B_FLAG_APP_VALID)
            return BOOT_START_APP;
        /* Recovery: nothing else to start. Locked out, or no noise for codes:
         * no code until a power cycle or reset, FAILED reported meanwhile. */
        if (!boot_locked() && b->status.detail != SH01B_FAIL_ENTROPY)
            wait_for_code(b, now);
        break;
    }
    return BOOT_STAY;
}

bool boot_report_over(const boot_t *b, uint32_t now) { return expired(now, b->deadline); }

uint32_t boot_poll_ms(const boot_t *b) {
    return b->status.state == SH01B_STATE_RECEIVING ? SH01B_POLL_DATA_MS : SH01B_POLL_IDLE_MS;
}
