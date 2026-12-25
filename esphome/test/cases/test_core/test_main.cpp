#include <stdio.h>
#include <string.h>
#include <unity.h>

#include "command_log.h"
#include "dryer_link.h"

void setUp() {}
void tearDown() {}

static sh01r_status_t dryer(uint8_t ackSeq = 0, uint8_t ackResult = SH01R_RES_NONE,
                            uint16_t bootId = 0xBEEF) {
    sh01r_status_t s{};
    s.boot_id = bootId;
    s.state = SH01R_STATE_DRYING;
    s.chamber_c_x10 = -123;
    s.humidity_x10 = 0x1234;
    s.ntc_adc_x10 = SH01R_U16_UNKNOWN;
    s.target_c = 55;
    s.fan_pct = 80;
    s.remaining_min = 0x0102;
    s.total_min = 5760;
    s.flags = SH01R_FLAG_HEATER_ON | SH01R_FLAG_SENSOR_SHT4X;
    s.error_code = 3;
    s.profile = 0xFF;
    s.ack_seq = ackSeq;
    s.ack_result = ackResult;
    s.fw_major = 1;
    s.fw_minor = 2;
    return s;
}

static bool feed(DryerLink &link, const sh01r_status_t &s, uint32_t now) {
    uint8_t raw[SH01R_STATUS_LEN];
    sh01r_status_pack(&s, raw);
    return link.receive(raw, sizeof raw, now);
}

static sh01r_cmd_t presented(const DryerLink &link) {
    uint8_t raw[SH01R_CMD_LEN];
    link.commandFrame(raw);
    sh01r_cmd_t c{};
    TEST_ASSERT_TRUE(sh01r_cmd_unpack(raw, &c));
    return c;
}

static void test_status_decodes_through_link() {
    DryerLink link;
    const sh01r_status_t in = dryer(9, SH01R_RES_OK);
    TEST_ASSERT_TRUE(feed(link, in, 100));
    const sh01r_status_t &out = link.status();
    TEST_ASSERT_EQUAL_UINT16(0xBEEF, out.boot_id);
    TEST_ASSERT_EQUAL_INT16(-123, out.chamber_c_x10);
    TEST_ASSERT_EQUAL_UINT16(0x1234, out.humidity_x10);
    TEST_ASSERT_EQUAL_UINT16(SH01R_U16_UNKNOWN, out.ntc_adc_x10);
    TEST_ASSERT_EQUAL_UINT16(0x0102, out.remaining_min);
    TEST_ASSERT_EQUAL_UINT16(5760, out.total_min);
    TEST_ASSERT_EQUAL_UINT8(9, out.ack_seq);
    TEST_ASSERT_EQUAL_UINT8(2, out.fw_minor);
}

static void test_bad_frames_are_ignored() {
    const struct {
        const char *name;
        size_t len;
        int corrupt;  // byte index to flip, -1 = none
    } cases[] = {{"short", 25, -1}, {"long", 27, -1},    {"magic", 26, 0},
                 {"version", 26, 1}, {"payload", 26, 7}, {"crc", 26, 25}};
    for (const auto &c : cases) {
        DryerLink link;
        uint8_t raw[SH01R_STATUS_LEN + 1] = {};
        const sh01r_status_t s = dryer();
        sh01r_status_pack(&s, raw);
        if (c.corrupt >= 0)
            raw[c.corrupt] ^= 0x01;
        TEST_ASSERT_FALSE_MESSAGE(link.receive(raw, c.len, 10), c.name);
        TEST_ASSERT_FALSE_MESSAGE(link.online(10), c.name);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, link.framesBad(), c.name);
    }
}

static void test_command_is_presented() {
    DryerLink link;
    TEST_ASSERT_EQUAL_UINT8(SH01R_OP_NOP, presented(link).op);
    TEST_ASSERT_EQUAL_UINT16(0, presented(link).boot_echo);
    feed(link, dryer(), 0);
    TEST_ASSERT_EQUAL_UINT16(0xBEEF, presented(link).boot_echo);
    TEST_ASSERT_TRUE(link.submit(SH01R_OP_START, 50, 360, 100, 1) == Outcome::Pending);
    const sh01r_cmd_t c = presented(link);
    TEST_ASSERT_EQUAL_UINT8(1, c.seq);
    TEST_ASSERT_EQUAL_UINT8(SH01R_OP_START, c.op);
    TEST_ASSERT_EQUAL_UINT8(50, c.temp_c);
    TEST_ASSERT_EQUAL_UINT16(360, c.minutes);
    TEST_ASSERT_EQUAL_UINT8(100, c.fan_pct);
    TEST_ASSERT_TRUE(link.submit(SH01R_OP_STOP, 0, 0, 0, 2) == Outcome::Busy);
    TEST_ASSERT_EQUAL_UINT8(SH01R_OP_START, presented(link).op);
}

static void test_ack_handling() {
    const struct {
        const char *name;
        uint8_t ackSeq, ackResult;
        Outcome expect;
    } cases[] = {
        {"ok", 1, SH01R_RES_OK, Outcome::Ok},
        {"range", 1, SH01R_RES_BAD_RANGE, Outcome::BadRange},
        {"state", 1, SH01R_RES_BAD_STATE, Outcome::BadState},
        {"op", 1, SH01R_RES_BAD_OP, Outcome::BadOp},
        {"fault", 1, SH01R_RES_FAULT, Outcome::Fault},
        {"locked", 1, SH01R_RES_LOCKED, Outcome::Locked},
        {"unknown code", 1, 200, Outcome::BadOp},
        {"other seq", 7, SH01R_RES_OK, Outcome::Pending},
        {"nothing processed", 1, SH01R_RES_NONE, Outcome::Pending},
    };
    for (const auto &c : cases) {
        DryerLink link;
        feed(link, dryer(), 0);
        link.submit(SH01R_OP_STOP, 0, 0, 0, 1);
        feed(link, dryer(c.ackSeq, c.ackResult), 1000);
        TEST_ASSERT_TRUE_MESSAGE(link.last().outcome == c.expect, c.name);
        const sh01r_cmd_t f = presented(link);
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(1, f.seq, c.name);
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(
            c.expect == Outcome::Pending ? SH01R_OP_STOP : SH01R_OP_NOP, f.op, c.name);
    }
}

static void test_next_seq_skips_the_one_the_dryer_last_processed() {
    const struct {
        const char *name;
        uint8_t ackSeq, ackResult, expect;
    } cases[] = {
        {"esp rebooted", 1, SH01R_RES_OK, 2},
        {"unrelated ack", 40, SH01R_RES_OK, 1},
        {"dryer rebooted", 0, SH01R_RES_NONE, 1},
    };
    for (const auto &c : cases) {
        DryerLink link;
        feed(link, dryer(c.ackSeq, c.ackResult), 0);
        link.submit(SH01R_OP_STOP, 0, 0, 0, 1);
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(c.expect, presented(link).seq, c.name);
    }
}

static void test_unacked_command_times_out_and_is_withdrawn() {
    // Across the millis() wrap.
    const uint32_t t0 = UINT32_MAX - 4000;
    DryerLink link;
    feed(link, dryer(), t0);
    link.submit(SH01R_OP_START, 50, 60, 100, t0);
    link.tick(t0 + 9999);
    TEST_ASSERT_TRUE(link.last().outcome == Outcome::Pending);
    link.tick(t0 + 10000);
    TEST_ASSERT_TRUE(link.last().outcome == Outcome::Unknown);
    TEST_ASSERT_EQUAL_UINT8(SH01R_OP_NOP, presented(link).op);
}

// The command under test gets seq 1; the dryer has acked seq 9 before it, or
// nothing at all. A new boot id means the dryer rebooted.
static void test_late_ack_and_dryer_reboot() {
    const struct {
        const char *name;
        uint8_t beforeResult;
        uint32_t frameAt;  // past kAckTimeoutMs = after the command expired
        uint8_t ackSeq, ackResult;
        uint16_t bootId;
        Outcome expect;
        uint32_t reboots;
    } cases[] = {
        {"late ack", SH01R_RES_OK, 10500, 1, SH01R_RES_OK, 1, Outcome::Ok, 0},
        {"late refusal", SH01R_RES_OK, 10500, 1, SH01R_RES_FAULT, 1, Outcome::Fault, 0},
        {"late, other seq", SH01R_RES_OK, 10500, 9, SH01R_RES_OK, 1, Outcome::Unknown, 0},
        {"reboot while pending", SH01R_RES_OK, 1000, 0, SH01R_RES_NONE, 2, Outcome::Unknown, 1},
        {"reboot before the first ack", SH01R_RES_NONE, 1000, 0, SH01R_RES_NONE, 2,
         Outcome::Unknown, 1},
        {"ack state alone is no reboot", SH01R_RES_OK, 1000, 0, SH01R_RES_NONE, 1,
         Outcome::Pending, 0},
    };
    for (const auto &c : cases) {
        DryerLink link;
        feed(link, dryer(9, c.beforeResult, 1), 0);
        link.submit(SH01R_OP_STOP, 0, 0, 0, 1);
        feed(link, dryer(c.ackSeq, c.ackResult, c.bootId), c.frameAt);
        feed(link, dryer(c.ackSeq, c.ackResult, c.bootId), c.frameAt + 1000);
        TEST_ASSERT_TRUE_MESSAGE(link.last().outcome == c.expect, c.name);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(c.reboots, link.dryerReboots(), c.name);
        const sh01r_cmd_t f = presented(link);
        TEST_ASSERT_EQUAL_UINT16_MESSAGE(c.bootId, f.boot_echo, c.name);
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(
            c.expect == Outcome::Pending ? SH01R_OP_STOP : SH01R_OP_NOP, f.op, c.name);
    }
}

static void test_start_profile_validation() {
    const struct {
        long temp, minutes, fan;
        bool valid;
    } cases[] = {
        {40, 60, 10, true},    {70, 5760, 100, true}, {50, 1920, 50, true},  {35, 60, 50, false},
        {75, 60, 50, false},   {52, 60, 50, false},   {50, 0, 50, false},    {50, 90, 50, false},
        {50, 420, 50, false},  {50, 5820, 50, false}, {50, 60, 0, false},    {50, 60, 55, false},
        {50, 60, 110, false},
    };
    for (const auto &c : cases) {
        char name[32];
        snprintf(name, sizeof name, "%ld/%ld/%ld", c.temp, c.minutes, c.fan);
        TEST_ASSERT_EQUAL_MESSAGE(c.valid, validStart(c.temp, c.minutes, c.fan), name);
    }
}

static void test_offline_detection() {
    DryerLink link;
    TEST_ASSERT_TRUE(link.submit(SH01R_OP_STOP, 0, 0, 0, 0) == Outcome::Offline);
    feed(link, dryer(), 1000);
    // One failed transfer (poll + backoff, plus bus time) must not flap the link.
    TEST_ASSERT_TRUE(link.online(1000 + SH01R_POLL_MS + SH01R_BACKOFF_MS + 100));
    TEST_ASSERT_TRUE(link.online(10999));
    TEST_ASSERT_FALSE(link.online(11000));
    TEST_ASSERT_TRUE(link.submit(SH01R_OP_STOP, 0, 0, 0, 11000) == Outcome::Offline);
    TEST_ASSERT_EQUAL_UINT8(SH01R_OP_NOP, presented(link).op);
    // Stays offline after millis() has gone all the way round.
    link.tick(11000);
    TEST_ASSERT_FALSE(link.online(1001));
}

// The "Last command" text a client polls: one log, a row per step.
static void test_last_command_text() {
    enum Step { Record, Follow };
    const struct {
        Step step;
        uint8_t op;
        Outcome outcome;
        uint32_t linkId;
        const char *expect;
    } steps[] = {
        {Follow, SH01R_OP_NOP, Outcome::None, 0, ""},  // nothing attempted yet
        {Record, SH01R_OP_START, Outcome::Pending, 1, "1 start pending"},
        {Follow, SH01R_OP_START, Outcome::Ok, 1, "1 start ok"},
        {Record, SH01R_OP_SET_FAN, Outcome::Pending, 2, "2 set_fan pending"},
        {Record, SH01R_OP_STOP, Outcome::Busy, 0, "3 stop busy"},
        {Follow, SH01R_OP_SET_FAN, Outcome::Ok, 2, "3 stop busy"},  // ack of an older attempt
        {Record, SH01R_OP_SET_REMAINING, Outcome::Pending, 3, "4 set_remaining pending"},
        {Follow, SH01R_OP_SET_REMAINING, Outcome::Unknown, 3, "4 set_remaining unknown"},
        {Follow, SH01R_OP_SET_REMAINING, Outcome::BadState, 3, "4 set_remaining bad_state"},  // late ack
        {Record, SH01R_OP_SET_TEMP, Outcome::BadRange, 0, "5 set_temp bad_range"},
    };
    CommandLog log;
    for (const auto &s : steps) {
        if (s.step == Record)
            log.record(s.op, s.outcome, s.linkId);
        else
            log.follow({s.linkId, s.op, s.outcome, 0});
        char text[40];
        log.format(text, sizeof text);
        TEST_ASSERT_EQUAL_STRING(s.expect, text);
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_status_decodes_through_link);
    RUN_TEST(test_bad_frames_are_ignored);
    RUN_TEST(test_command_is_presented);
    RUN_TEST(test_ack_handling);
    RUN_TEST(test_next_seq_skips_the_one_the_dryer_last_processed);
    RUN_TEST(test_unacked_command_times_out_and_is_withdrawn);
    RUN_TEST(test_late_ack_and_dryer_reboot);
    RUN_TEST(test_offline_detection);
    RUN_TEST(test_start_profile_validation);
    RUN_TEST(test_last_command_text);
    return UNITY_END();
}
