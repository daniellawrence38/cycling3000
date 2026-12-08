/* test_fw_boot_logic.c: host unit tests for the boot guard's pure logic (fw/main/boot_logic.c). */
#include <string.h>

#include "../../fw/main/boot_logic.c"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

/* One boot that enters the given stage and then "hangs" (the next bg_begin sees the record). */
static bg_boot_t failing_boot(bg_rec_t *r, bg_stage_t hang_in)
{
    bg_boot_t b;
    bg_begin(r, 1, &b);
    bg_enter(r, hang_in);
    return b;
}

static void test_fresh_record_gets_one_strike(void)
{
    bg_rec_t r;
    bg_boot_t b;
    memset(&r, 0xA5, sizeof r); /* power-on garbage */
    bg_begin(&r, 1, &b);
    TEST_ASSERT_TRUE(b.rec_fresh);
    TEST_ASSERT_FALSE(b.safe);
    TEST_ASSERT_EQUAL_UINT8(1, b.strikes_now);
    TEST_ASSERT_EQUAL_UINT8(BG_STAGE_NONE, b.last_stage);
    TEST_ASSERT_TRUE(bg_rec_valid(&r));
    TEST_ASSERT_EQUAL_UINT8(BG_STAGE_ENTRY, r.stage);
}

static void test_untrusted_reset_reason_discards_a_valid_record(void)
{
    bg_rec_t r;
    bg_boot_t b;
    bg_begin(&r, 1, &b);
    bg_begin(&r, 1, &b);
    TEST_ASSERT_EQUAL_UINT8(2, r.strikes);
    bg_begin(&r, 0, &b); /* power-on: the RTC contents are not believed */
    TEST_ASSERT_TRUE(b.rec_fresh);
    TEST_ASSERT_EQUAL_UINT8(1, r.strikes);
}

static void test_deliberate_reset_is_not_a_strike(void)
{
    bg_rec_t r;
    bg_boot_t b;
    bg_begin(&r, BG_TRUST_FAULT, &b);
    bg_begin(&r, BG_TRUST_FAULT, &b);
    bg_begin(&r, BG_TRUST_FAULT, &b);
    TEST_ASSERT_EQUAL_UINT8(3, r.strikes);
    bg_begin(&r, BG_TRUST_DELIBERATE, &b); /* flashed over USB: starts counting again */
    TEST_ASSERT_FALSE(b.safe);
    TEST_ASSERT_FALSE(b.rec_fresh);
    TEST_ASSERT_EQUAL_UINT8(3, b.strikes_before);
    TEST_ASSERT_EQUAL_UINT8(1, r.strikes);
    TEST_ASSERT_EQUAL_UINT8(0, r.skip_mask);
}

static void test_corrupt_record_is_discarded(void)
{
    bg_rec_t r;
    bg_boot_t b;
    bg_begin(&r, 1, &b);
    bg_enter(&r, BG_STAGE_BLE);
    r.strikes = 7; /* torn or flipped without resealing */
    bg_begin(&r, 1, &b);
    TEST_ASSERT_TRUE(b.rec_fresh);
    TEST_ASSERT_FALSE(b.safe);
    TEST_ASSERT_EQUAL_UINT8(1, r.strikes);
    TEST_ASSERT_EQUAL_UINT8(0, r.skip_mask);

    /* all-zero memory does not check out either */
    memset(&r, 0, sizeof r);
    TEST_ASSERT_FALSE(bg_rec_valid(&r));
    /* nor does a record with an out-of-range stage, even sealed */
    bg_begin(&r, 0, &b);
    r.stage = 99;
    bg_rec_seal(&r);
    TEST_ASSERT_FALSE(bg_rec_valid(&r));
    /* nor one claiming to skip a stage that may not be skipped */
    bg_begin(&r, 0, &b);
    r.skip_mask = (uint8_t)(1u << BG_STAGE_DISPLAY);
    bg_rec_seal(&r);
    TEST_ASSERT_FALSE(bg_rec_valid(&r));
}

static void test_three_strikes_then_safe_boot_skips_optional_stage(void)
{
    bg_rec_t r;
    bg_boot_t b;
    memset(&r, 0, sizeof r);
    for (int i = 1; i <= BG_STRIKE_LIMIT; i++) {
        b = failing_boot(&r, BG_STAGE_BLE);
        TEST_ASSERT_FALSE(b.safe);
        TEST_ASSERT_EQUAL_UINT8(i, b.strikes_now);
        TEST_ASSERT_FALSE(bg_skip(&b, BG_STAGE_BLE));
    }
    /* the fourth boot: three failed boots, the last in BLE */
    bg_begin(&r, 1, &b);
    TEST_ASSERT_TRUE(b.safe);
    TEST_ASSERT_EQUAL_UINT8(BG_STAGE_BLE, b.last_stage);
    TEST_ASSERT_TRUE(bg_skip(&b, BG_STAGE_BLE));
    TEST_ASSERT_FALSE(bg_skip(&b, BG_STAGE_STORAGE));
    TEST_ASSERT_FALSE(bg_skip(&b, BG_STAGE_DISPLAY));
    TEST_ASSERT_EQUAL_UINT8(BG_STRIKE_LIMIT, r.strikes); /* not counted again */
    TEST_ASSERT_TRUE(bg_rec_valid(&r));
}

static void test_safe_boot_does_not_count_and_remembers_skips(void)
{
    bg_rec_t r;
    bg_boot_t b;
    memset(&r, 0, sizeof r);
    for (int i = 0; i < BG_STRIKE_LIMIT; i++)
        failing_boot(&r, BG_STAGE_BLE);
    /* safe boot #1 (skips BLE) dies in STORAGE */
    bg_begin(&r, 1, &b);
    TEST_ASSERT_TRUE(b.safe);
    bg_enter(&r, BG_STAGE_STORAGE);
    /* safe boot #2 skips both, and BLE is still remembered although this boot never saw it */
    bg_begin(&r, 1, &b);
    TEST_ASSERT_TRUE(b.safe);
    TEST_ASSERT_TRUE(bg_skip(&b, BG_STAGE_STORAGE));
    TEST_ASSERT_TRUE(bg_skip(&b, BG_STAGE_BLE));
    TEST_ASSERT_EQUAL_UINT8(BG_STRIKE_LIMIT, r.strikes);
    /* it runs stable: everything is cleared and the next boot is a normal one */
    TEST_ASSERT_TRUE(bg_stable(&r));
    TEST_ASSERT_FALSE(bg_stable(&r)); /* nothing left to change */
    bg_begin(&r, 1, &b);
    TEST_ASSERT_FALSE(b.safe);
    TEST_ASSERT_EQUAL_UINT8(1, b.strikes_now);
    TEST_ASSERT_EQUAL_UINT8(0, b.skip_mask);
}

static void test_non_optional_stage_is_not_skipped(void)
{
    bg_rec_t r;
    bg_boot_t b;
    memset(&r, 0, sizeof r);
    for (int i = 0; i < BG_STRIKE_LIMIT; i++)
        failing_boot(&r, BG_STAGE_DISPLAY);
    bg_begin(&r, 1, &b);
    TEST_ASSERT_TRUE(b.safe);
    TEST_ASSERT_EQUAL_UINT8(0, b.skip_mask);
    TEST_ASSERT_FALSE(bg_skip(&b, BG_STAGE_DISPLAY));
    TEST_ASSERT_FALSE(bg_skip(&b, BG_STAGE_NRF));
    TEST_ASSERT_FALSE(bg_skip(&b, BG_STAGE_UI));
    TEST_ASSERT_EQUAL_UINT8(BG_STRIKE_LIMIT, r.strikes);
}

static void test_run_stage_hang_skips_nothing(void)
{
    bg_rec_t r;
    bg_boot_t b;
    memset(&r, 0, sizeof r);
    for (int i = 0; i < BG_STRIKE_LIMIT; i++)
        failing_boot(&r, BG_STAGE_RUN);
    bg_begin(&r, 1, &b);
    TEST_ASSERT_TRUE(b.safe);
    TEST_ASSERT_EQUAL_UINT8(0, b.skip_mask);
}

static void test_stable_boots_never_accumulate_strikes(void)
{
    bg_rec_t r;
    bg_boot_t b;
    memset(&r, 0, sizeof r);
    for (int i = 0; i < 50; i++) {
        bg_begin(&r, 1, &b);
        TEST_ASSERT_FALSE(b.safe);
        TEST_ASSERT_EQUAL_UINT8(1, b.strikes_now);
        bg_enter(&r, BG_STAGE_RUN);
        bg_stable(&r);
    }
    /* two failures, a good boot, two failures: still no safe boot */
    failing_boot(&r, BG_STAGE_BLE);
    failing_boot(&r, BG_STAGE_BLE);
    bg_begin(&r, 1, &b);
    bg_stable(&r);
    failing_boot(&r, BG_STAGE_BLE);
    bg_begin(&r, 1, &b);
    TEST_ASSERT_FALSE(b.safe);
}

static void test_enter_ignores_invalid_record_and_bad_stage(void)
{
    bg_rec_t r;
    bg_boot_t b;
    memset(&r, 0, sizeof r);
    bg_enter(&r, BG_STAGE_NRF); /* invalid record: untouched */
    TEST_ASSERT_EQUAL_UINT8(0, r.stage);
    bg_begin(&r, 1, &b);
    bg_enter(&r, (bg_stage_t)200);
    TEST_ASSERT_EQUAL_UINT8(BG_STAGE_ENTRY, r.stage);
    TEST_ASSERT_TRUE(bg_rec_valid(&r));
}

static void test_uptime_threshold_and_names(void)
{
    TEST_ASSERT_FALSE(bg_uptime_stable(BG_STABLE_MS - 1));
    TEST_ASSERT_TRUE(bg_uptime_stable(BG_STABLE_MS));
    TEST_ASSERT_EQUAL_STRING("ble", bg_stage_name(BG_STAGE_BLE));
    TEST_ASSERT_EQUAL_STRING("invalid", bg_stage_name(99));
    TEST_ASSERT_TRUE(bg_stage_optional(BG_STAGE_STORAGE));
    TEST_ASSERT_FALSE(bg_stage_optional(BG_STAGE_UI));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_fresh_record_gets_one_strike);
    RUN_TEST(test_untrusted_reset_reason_discards_a_valid_record);
    RUN_TEST(test_corrupt_record_is_discarded);
    RUN_TEST(test_three_strikes_then_safe_boot_skips_optional_stage);
    RUN_TEST(test_safe_boot_does_not_count_and_remembers_skips);
    RUN_TEST(test_non_optional_stage_is_not_skipped);
    RUN_TEST(test_run_stage_hang_skips_nothing);
    RUN_TEST(test_stable_boots_never_accumulate_strikes);
    RUN_TEST(test_enter_ignores_invalid_record_and_bad_stage);
    RUN_TEST(test_uptime_threshold_and_names);
    RUN_TEST(test_deliberate_reset_is_not_a_strike);
    return UNITY_END();
}
