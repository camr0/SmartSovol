#include "boot.h"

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

static void wait_for_confirm(boot_t *b, uint32_t now) {
    b->status.state = SH01B_STATE_WAIT_CONFIRM;
    b->status.detail = 0u;
    b->status.want_offset = 0u;
    b->status.image_len = 0u;
    b->hold = BOOT_HOLD_UNARMED; /* a key held since before the prompt approves nothing */
    b->key_at = now;
    b->deadline = now + SH01B_CONFIRM_TIMEOUT_MS;
    boot_port_show_prompt();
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
    b->status.session = boot_port_session();
    b->status.boot_major = SH01_BOOT_MAJOR;
    b->status.boot_minor = SH01_BOOT_MINOR;
    b->status.flags = boot_app_valid() ? SH01B_FLAG_APP_VALID : 0u;
    wait_for_confirm(b, now);
}

/* Approved: the record goes first, so from here on no app is valid until
 * the new one is written, verified and committed. */
static void accept(boot_t *b, const sh01b_reply_t *offer, uint32_t now) {
    uint32_t length = offer->image_len;
    bool ok = boot_port_erase(SH01B_RECORD_BASE);
    for (uint32_t page = 0u; ok && page < length; page += SH01B_PAGE_BYTES) {
        boot_port_busy();
        ok = boot_port_erase(SH01B_APP_BASE + page);
    }
    if (!ok) {
        finish(b, now, SH01B_FAIL_FLASH);
        return;
    }
    b->image_crc = offer->image_crc;
    b->status.flags = 0u;
    b->status.state = SH01B_STATE_RECEIVING;
    b->status.detail = 0u;
    b->status.image_len = (uint16_t)length;
    b->deadline = now + SH01B_DATA_TIMEOUT_MS;
    boot_port_show_progress(0u);
}

/* One key sample of M at `now`. True when it completes a hold, which spends
 * it: the caller has this one exchange to take the offer.
 *
 *   any       sample gap > KEY_GAP_MS  HOLDING -> UNARMED, then as below
 *   UNARMED   M up                     -> RELEASING(now)
 *   RELEASING M down                   -> UNARMED
 *             M up, RELEASE_MS since   -> READY
 *   READY     M down                   -> HOLDING(now)
 *   HOLDING   M up                     -> READY
 *             M down, HOLD_MS since    -> UNARMED, true
 */
static bool hold_step(boot_t *b, bool m, uint32_t now) {
    if (now - b->key_at > SH01_BOOT_KEY_GAP_MS && b->hold == BOOT_HOLD_HOLDING)
        b->hold = BOOT_HOLD_UNARMED;
    b->key_at = now;
    switch (b->hold) {
    case BOOT_HOLD_UNARMED:
        if (!m) {
            b->hold = BOOT_HOLD_RELEASING;
            b->since = now;
        }
        break;
    case BOOT_HOLD_RELEASING:
        if (m)
            b->hold = BOOT_HOLD_UNARMED;
        else if (now - b->since >= SH01_BOOT_RELEASE_MS)
            b->hold = BOOT_HOLD_READY;
        break;
    case BOOT_HOLD_READY:
        if (m) {
            b->hold = BOOT_HOLD_HOLDING;
            b->since = now;
        }
        break;
    default: /* HOLDING */
        if (!m)
            b->hold = BOOT_HOLD_READY;
        else if (now - b->since >= SH01B_HOLD_MS) {
            b->hold = BOOT_HOLD_UNARMED;
            return true;
        }
        break;
    }
    return false;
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
    boot_keys_t keys = boot_port_key(); /* first: `now` is when they were read */
    uint8_t out[SH01B_STATUS_LEN], in[SH01B_REPLY_LEN];
    sh01b_reply_t r;
    sh01b_status_pack(&b->status, out);
    bool got = boot_port_exchange(out, in) && sh01b_reply_unpack(in, &r) &&
               r.session_echo == b->status.session;
    switch (b->status.state) {
    case SH01B_STATE_WAIT_CONFIRM:
    case SH01B_STATE_RECEIVING:
        if (expired(now, b->deadline))
            finish(b, now, SH01B_FAIL_TIMEOUT);
        /* Someone at the dryer cancels; in recovery, and once the old app is
         * erased, there is nothing to go back to. */
        else if ((b->status.flags & SH01B_FLAG_APP_VALID) && (keys & BOOT_KEY_OTHER))
            finish(b, now, SH01B_FAIL_ABORTED);
        else if (got && r.type == SH01B_REPLY_ABORT)
            finish(b, now, SH01B_FAIL_ABORTED);
        else if (b->status.state == SH01B_STATE_RECEIVING) {
            if (got && r.type == SH01B_REPLY_DATA)
                receive(b, &r, now);
        }
        /* Only an offer in the exchange that completes the hold is taken: a
         * bridge gone since its last one would leave the erased app
         * unreplaced. Length 0 offers nothing. */
        else if (hold_step(b, (keys & BOOT_KEY_M) != 0u, now) && got && r.type == SH01B_REPLY_HEADER &&
                 r.image_len && r.image_len <= SH01B_APP_MAX)
            accept(b, &r, now);
        break;
    default: /* DONE, FAILED: keep reporting until the deadline */
        if (!expired(now, b->deadline))
            break;
        if (b->status.flags & SH01B_FLAG_APP_VALID)
            return BOOT_START_APP;
        wait_for_confirm(b, now); /* recovery: nothing else to start */
        break;
    }
    return BOOT_STAY;
}

uint32_t boot_poll_ms(const boot_t *b) {
    return b->status.state == SH01B_STATE_RECEIVING ? SH01B_POLL_DATA_MS : SH01B_POLL_IDLE_MS;
}
