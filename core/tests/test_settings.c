/* Brief 5.9: two-slot settings and sensor bonds, including a power cut at every byte of a save. */
#include <string.h>

#include "cc700/settings.h"
#include "cc700/util.h"
#include "memfs.h"
#include "unity.h"

static hal_fs_t *fs;
void setUp(void) { fs = memfs_new(); }
void tearDown(void) { memfs_free(fs); }

static void test_defaults_when_empty(void)
{
    cc_settings_t s;
    cc_slots_t sl;
    TEST_ASSERT_EQUAL_INT(0, cc_settings_load(fs, &s, &sl));
    TEST_ASSERT_EQUAL_UINT16(200, s.ftp);
    TEST_ASSERT_EQUAL_INT(-1, sl.newest);
    TEST_ASSERT_EQUAL_INT(0, cc_settings_save(fs, &s, &sl));
    TEST_ASSERT_TRUE(memfs_exists(fs, CC_SETTINGS_A)); /* first save goes to slot a */
    TEST_ASSERT_FALSE(memfs_exists(fs, CC_SETTINGS_B));
}

static void test_alternates_and_newest_wins(void)
{
    cc_settings_t s, r;
    cc_slots_t sl;
    cc_settings_load(fs, &s, &sl);
    for (int i = 0; i < 7; i++) {
        s.ftp = (uint16_t)(250 + i);
        TEST_ASSERT_EQUAL_INT(0, cc_settings_save(fs, &s, &sl));
        TEST_ASSERT_EQUAL_INT(i % 2, sl.newest);
        cc_slots_t l2;
        TEST_ASSERT_EQUAL_INT(1, cc_settings_load(fs, &r, &l2));
        TEST_ASSERT_EQUAL_UINT16(250 + i, r.ftp);
    }
}

static void test_seq_wraps(void)
{
    uint8_t a[64], b[64];
    cc_settings_t s, r;
    cc_slots_t sl;
    cc_settings_defaults(&s);
    s.ftp = 111;
    cc_settings_encode(&s, 0xFFFFFFFFu, a);
    s.ftp = 222;
    cc_settings_encode(&s, 0u, b); /* wrapped: newer */
    memfs_put(fs, CC_SETTINGS_A, a, 39);
    memfs_put(fs, CC_SETTINGS_B, b, 39);
    TEST_ASSERT_EQUAL_INT(1, cc_settings_load(fs, &r, &sl));
    TEST_ASSERT_EQUAL_UINT16(222, r.ftp);
    TEST_ASSERT_EQUAL_INT(1, sl.newest);
}

static void test_corrupt_both_keeps_files(void)
{
    uint8_t junk[39] = {'C', 'S', 2};
    cc_settings_t r;
    cc_slots_t sl;
    memfs_put(fs, CC_SETTINGS_A, junk, 39);
    memfs_put(fs, CC_SETTINGS_B, junk, 10);
    TEST_ASSERT_EQUAL_INT(0, cc_settings_load(fs, &r, &sl));
    TEST_ASSERT_EQUAL_UINT16(200, r.ftp);
    TEST_ASSERT_EQUAL_INT64(39, memfs_file_size(fs, CC_SETTINGS_A)); /* left for diagnosis */
    TEST_ASSERT_EQUAL_INT64(10, memfs_file_size(fs, CC_SETTINGS_B));
    r.ftp = 300;
    TEST_ASSERT_EQUAL_INT(0, cc_settings_save(fs, &r, &sl));
    TEST_ASSERT_EQUAL_INT64(10, memfs_file_size(fs, CC_SETTINGS_B)); /* went to slot a */
    TEST_ASSERT_EQUAL_INT(1, cc_settings_load(fs, &r, &sl));
    TEST_ASSERT_EQUAL_UINT16(300, r.ftp);
}

static void test_power_cut_every_byte(void)
{
    /* Two saves already made (slots a and b both valid), then a third save cut at every byte. */
    for (int cut = 0; cut <= 40; cut++) {
        memfs_reset(fs);
        cc_settings_t s, r;
        cc_slots_t sl;
        cc_settings_load(fs, &s, &sl);
        s.ftp = 240; cc_settings_save(fs, &s, &sl);
        s.ftp = 250; cc_settings_save(fs, &s, &sl);
        s.ftp = 260;
        memfs_cut_after_bytes(fs, cut);
        int rc = cc_settings_save(fs, &s, &sl);
        memfs_power_cycle(fs);
        cc_slots_t l2;
        TEST_ASSERT_EQUAL_INT_MESSAGE(1, cc_settings_load(fs, &r, &l2), "nothing loadable");
        if (cut < 39) {
            TEST_ASSERT_NOT_EQUAL(0, rc);
            TEST_ASSERT_EQUAL_UINT16_MESSAGE(250, r.ftp, "previous settings lost");
        } else {
            TEST_ASSERT_EQUAL_UINT16(260, r.ftp);
        }
    }
    /* And the very first save cut at every byte: defaults or the new record, never a crash */
    for (int cut = 0; cut <= 40; cut++) {
        memfs_reset(fs);
        cc_settings_t s, r;
        cc_slots_t sl;
        cc_settings_load(fs, &s, &sl);
        s.ftp = 260;
        memfs_cut_after_bytes(fs, cut);
        cc_settings_save(fs, &s, &sl);
        memfs_power_cycle(fs);
        int got = cc_settings_load(fs, &r, &sl);
        TEST_ASSERT_EQUAL_UINT16(got ? 260 : 200, r.ftp);
        TEST_ASSERT_EQUAL_INT(cut >= 39, got);
    }
}

/* An ANT+ sensor is an ordinary bond with addr_type CC_BOND_ADDR_ANT (Q61): the file format is unchanged, it
   round-trips, and one bond per kind means a BLE bond of the same kind is replaced by it and the reverse. */
static void test_ant_bonds_use_the_existing_format(void)
{
    cc_bonds_t b, r;
    cc_slots_t sl;
    memset(&b, 0, sizeof b);
    cc_bond_t ble = {1, 0, {0xB9, 0x41, 3, 4, 5, 6}, "PM500"};
    cc_bond_t ant_pm = {1, CC_BOND_ADDR_ANT, {11, 0x31, 0xD4, 5, 0, 0}, "ANT+ power"};
    cc_bond_t ant_hr = {2, CC_BOND_ADDR_ANT, {120, 0x39, 0x30, 1, 0, 0}, "ANT+ HR"};
    TEST_ASSERT_TRUE(CC_BOND_ADDR_ANT > 3); /* BLE address types are 0..3 */
    TEST_ASSERT_EQUAL_INT(0, cc_bonds_put(&b, &ble));
    TEST_ASSERT_EQUAL_INT(0, cc_bonds_put(&b, &ant_hr));
    TEST_ASSERT_EQUAL_INT(0, cc_bonds_save(fs, &b, &sl));
    TEST_ASSERT_EQUAL_INT(1, cc_bonds_load(fs, &r, &sl));
    TEST_ASSERT_EQUAL_UINT8(2, r.count);
    const cc_bond_t *h = cc_bonds_find(&r, 2);
    TEST_ASSERT_NOT_NULL(h);
    TEST_ASSERT_EQUAL_UINT8(CC_BOND_ADDR_ANT, h->addr_type);
    TEST_ASSERT_EQUAL_UINT8(120, h->addr[0]);
    TEST_ASSERT_EQUAL_STRING("ANT+ HR", h->name);
    TEST_ASSERT_EQUAL_UINT8(0, cc_bonds_find(&r, 1)->addr_type); /* the BLE meter is still BLE */
    /* the ANT+ meter replaces the BLE meter of the same kind: one per kind, never both */
    TEST_ASSERT_EQUAL_INT(0, cc_bonds_put(&r, &ant_pm));
    TEST_ASSERT_EQUAL_UINT8(2, r.count);
    TEST_ASSERT_EQUAL_UINT8(CC_BOND_ADDR_ANT, cc_bonds_find(&r, 1)->addr_type);
    TEST_ASSERT_EQUAL_INT(0, cc_bonds_put(&r, &ble)); /* and back */
    TEST_ASSERT_EQUAL_UINT8(2, r.count);
    TEST_ASSERT_EQUAL_UINT8(0, cc_bonds_find(&r, 1)->addr_type);
    /* an unsaved/forgotten ANT+ bond is removed like any other */
    TEST_ASSERT_EQUAL_INT(1, cc_bonds_remove(&r, 2));
    TEST_ASSERT_NULL(cc_bonds_find(&r, 2));
}

static void test_bonds(void)
{
    cc_bonds_t b, r;
    cc_slots_t sl;
    memset(&b, 0, sizeof b);
    TEST_ASSERT_EQUAL_INT(0, cc_bonds_load(fs, &r, &sl));
    TEST_ASSERT_EQUAL_UINT8(0, r.count);
    b.count = 2;
    b.b[0] = (cc_bond_t){1, 0, {1, 2, 3, 4, 5, 6}, "PM500 A1B2"};
    b.b[1] = (cc_bond_t){2, 1, {9, 8, 7, 6, 5, 4}, "HRM"};
    TEST_ASSERT_EQUAL_INT(0, cc_bonds_save(fs, &b, &sl));
    b.count = 1; /* forget the strap */
    TEST_ASSERT_EQUAL_INT(0, cc_bonds_save(fs, &b, &sl));
    TEST_ASSERT_EQUAL_INT(1, cc_bonds_load(fs, &r, &sl));
    TEST_ASSERT_EQUAL_UINT8(1, r.count);
    TEST_ASSERT_EQUAL_STRING("PM500 A1B2", r.b[0].name);
    for (int cut = 0; cut < 30; cut++) {
        cc_slots_t s2;
        cc_bonds_load(fs, &r, &s2);
        b.count = 2;
        memfs_cut_after_bytes(fs, cut);
        cc_bonds_save(fs, &b, &s2);
        memfs_power_cycle(fs);
        TEST_ASSERT_EQUAL_INT(1, cc_bonds_load(fs, &r, &s2));
        TEST_ASSERT_TRUE(r.count == 1 || r.count == 2);
        if (r.count == 2) { /* save completed: put it back to 1 for the next round */
            b.count = 1;
            cc_bonds_save(fs, &b, &s2);
        }
    }
}

/* One sensor of each kind: put replaces the same kind, remove forgets it, and the table survives a
 * save and load with the HR strap's random address type intact. */
static void test_bonds_one_of_each_kind(void)
{
    cc_bonds_t b, r;
    cc_slots_t sl;
    memset(&b, 0, sizeof b);
    cc_bonds_load(fs, &r, &sl);
    TEST_ASSERT_NULL(cc_bonds_find(&b, 1));
    cc_bond_t pm = {1, 0, {0x2E, 0x7C, 3, 4, 5, 6}, "PM500"};
    cc_bond_t pm2 = {1, 0, {0xD1, 0x90, 3, 4, 5, 6}, "PM500"};
    cc_bond_t hr = {2, 1, {0xB9, 0x41, 7, 6, 5, 0xC4}, ""};
    memset(hr.name, 'H', sizeof hr.name); /* no terminator: put must cut it to CC_BOND_NAME */
    TEST_ASSERT_EQUAL_INT(0, cc_bonds_put(&b, &pm));
    TEST_ASSERT_EQUAL_INT(0, cc_bonds_put(&b, &hr));
    TEST_ASSERT_EQUAL_UINT8(2, b.count);
    TEST_ASSERT_EQUAL_INT(0, cc_bonds_put(&b, &pm2)); /* replaces, never a second power meter */
    TEST_ASSERT_EQUAL_UINT8(2, b.count);
    TEST_ASSERT_EQUAL_HEX8(0xD1, cc_bonds_find(&b, 1)->addr[0]);
    TEST_ASSERT_EQUAL_UINT(CC_BOND_NAME, strlen(cc_bonds_find(&b, 2)->name)); /* truncated to fit the file */
    cc_bond_t bad = {4, 0, {0}, "x"}; /* kinds are 1 power, 2 heart rate, 3 trainer */
    TEST_ASSERT_EQUAL_INT(-1, cc_bonds_put(&b, &bad));
    TEST_ASSERT_EQUAL_INT(0, cc_bonds_put(&b, cc_bonds_find(&b, 2))); /* aliasing its own entry */
    TEST_ASSERT_EQUAL_UINT8(2, b.count);
    TEST_ASSERT_EQUAL_INT(0, cc_bonds_save(fs, &b, &sl));
    TEST_ASSERT_EQUAL_INT(1, cc_bonds_load(fs, &r, &sl));
    TEST_ASSERT_EQUAL_UINT8(1, cc_bonds_find(&r, 2)->addr_type);
    TEST_ASSERT_EQUAL_HEX8(0xC4, cc_bonds_find(&r, 2)->addr[5]);
    TEST_ASSERT_EQUAL_INT(1, cc_bonds_remove(&r, 1));
    TEST_ASSERT_EQUAL_INT(0, cc_bonds_remove(&r, 1));
    TEST_ASSERT_EQUAL_UINT8(1, r.count);
    TEST_ASSERT_NULL(cc_bonds_find(&r, 1));
    TEST_ASSERT_NOT_NULL(cc_bonds_find(&r, 2));
}

/* ---------------------------------------------------------------- rider profile (max HR, Q47) */

/* A unit set up before the profile record existed: its settings load exactly as before and max HR
   is not set (no zones). Neither record touches the other's files. */
static void test_profile_absent_on_an_existing_unit(void)
{
    cc_settings_t s, r;
    cc_slots_t sl, psl;
    cc_settings_defaults(&s);
    s.ftp = 275;
    s.ride_counter = 41;
    uint8_t rec[64];
    TEST_ASSERT_EQUAL_UINT(39, cc_settings_encode(&s, 7, rec)); /* the brief 5.9 record, unchanged */
    TEST_ASSERT_EQUAL_UINT8(2, rec[2]);
    memfs_put(fs, CC_SETTINGS_A, rec, 39);
    TEST_ASSERT_EQUAL_INT(1, cc_settings_load(fs, &r, &sl));
    TEST_ASSERT_EQUAL_UINT16(275, r.ftp);
    TEST_ASSERT_EQUAL_UINT32(41, r.ride_counter);
    cc_profile_t p;
    TEST_ASSERT_EQUAL_INT(0, cc_profile_load(fs, &p, &psl));
    TEST_ASSERT_EQUAL_UINT16(CC_MAXHR_OFF, p.max_hr);
    TEST_ASSERT_EQUAL_INT(-1, psl.newest);
    p.max_hr = 186;
    TEST_ASSERT_EQUAL_INT(0, cc_profile_save(fs, &p, &psl));
    TEST_ASSERT_TRUE(memfs_exists(fs, CC_PROFILE_A));
    TEST_ASSERT_FALSE(memfs_exists(fs, CC_PROFILE_B));
    TEST_ASSERT_EQUAL_INT64(39, memfs_file_size(fs, CC_SETTINGS_A));
    TEST_ASSERT_FALSE(memfs_exists(fs, CC_SETTINGS_B));
    TEST_ASSERT_EQUAL_INT(1, cc_settings_load(fs, &r, &sl));
    TEST_ASSERT_EQUAL_UINT16(275, r.ftp);
}

static void test_profile_round_trip_and_alternates(void)
{
    cc_profile_t p, r;
    cc_slots_t sl;
    cc_profile_load(fs, &p, &sl);
    static const uint16_t vals[] = {180, 0, 100, 230, 191, 0, 187};
    for (unsigned i = 0; i < sizeof vals / sizeof vals[0]; i++) {
        p.max_hr = vals[i];
        TEST_ASSERT_EQUAL_INT(0, cc_profile_save(fs, &p, &sl));
        TEST_ASSERT_EQUAL_INT((int)(i % 2), sl.newest);
        cc_slots_t l2;
        TEST_ASSERT_EQUAL_INT(1, cc_profile_load(fs, &r, &l2));
        TEST_ASSERT_EQUAL_UINT16(vals[i], r.max_hr);
        TEST_ASSERT_EQUAL_UINT32(sl.seq, l2.seq);
    }
    TEST_ASSERT_EQUAL_INT64(CC_PROFILE_LEN, memfs_file_size(fs, CC_PROFILE_A));
}

static void test_profile_decode_rules(void)
{
    cc_profile_t p, r;
    uint8_t b[64];
    uint32_t seq;
    cc_profile_defaults(&p);
    p.max_hr = 188;
    TEST_ASSERT_EQUAL_UINT(23, cc_profile_encode(&p, 5, b));
    TEST_ASSERT_EQUAL_INT(1, cc_profile_decode(b, 18, &r, &seq));
    TEST_ASSERT_EQUAL_UINT16(188, r.max_hr);
    TEST_ASSERT_EQUAL_UINT32(5, seq);
    /* a longer record of the same version (later fields) still loads; a garbage theme tail is dark */
    memset(b + 13, 0xA5, 8);
    TEST_ASSERT_EQUAL_INT(1, cc_profile_decode(b, 21, &r, &seq));
    TEST_ASSERT_EQUAL_UINT16(188, r.max_hr);
    TEST_ASSERT_EQUAL_UINT8(CC_THEME_DARK, r.theme);
    /* every flipped byte of the base record and every truncation below it is refused */
    for (int i = 0; i < 13; i++) {
        cc_profile_encode(&p, 5, b);
        b[i] ^= 0x10;
        TEST_ASSERT_EQUAL_INT(0, cc_profile_decode(b, 18, &r, &seq));
    }
    cc_profile_encode(&p, 5, b);
    for (size_t n = 0; n < 13; n++)
        TEST_ASSERT_EQUAL_INT(0, cc_profile_decode(b, n, &r, &seq));
    /* the settings magic is not a profile */
    cc_settings_t s;
    cc_settings_defaults(&s);
    cc_settings_encode(&s, 1, b);
    TEST_ASSERT_EQUAL_INT(0, cc_profile_decode(b, 39, &r, &seq));
    /* out of range with a good CRC: loads as "not set" */
    static const uint16_t bad[] = {1, 99, 231, 0xFFFF};
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        p.max_hr = bad[i];
        cc_profile_encode(&p, 9, b);
        TEST_ASSERT_EQUAL_INT(1, cc_profile_decode(b, 18, &r, &seq));
        TEST_ASSERT_EQUAL_UINT16(CC_MAXHR_OFF, r.max_hr);
    }
    TEST_ASSERT_TRUE(cc_max_hr_valid(0));
    TEST_ASSERT_TRUE(cc_max_hr_valid(100));
    TEST_ASSERT_TRUE(cc_max_hr_valid(230));
    TEST_ASSERT_FALSE(cc_max_hr_valid(99));
    TEST_ASSERT_FALSE(cc_max_hr_valid(231));
}

/* The theme rides in the profile record's tail (settings.h): round trip, defaults, and both
   directions of compatibility with firmware that predates it. */
static void test_profile_theme_compat(void)
{
    cc_profile_t p, r;
    uint8_t b[64];
    uint32_t seq;
    cc_profile_defaults(&p);
    TEST_ASSERT_EQUAL_UINT8(CC_THEME_DARK, p.theme);
    for (uint8_t t = 0; t < CC_THEME_N; t++) {
        p.theme = t;
        p.max_hr = 177;
        TEST_ASSERT_EQUAL_UINT(CC_PROFILE_LEN, cc_profile_encode(&p, 12, b));
        TEST_ASSERT_EQUAL_INT(1, cc_profile_decode(b, CC_PROFILE_LEN, &r, &seq));
        TEST_ASSERT_EQUAL_UINT8(t, r.theme);
        TEST_ASSERT_EQUAL_UINT16(177, r.max_hr);
    }
    /* an old 13-byte record (as firmware before the theme wrote it) loads, theme dark */
    p.theme = CC_THEME_LIGHT;
    cc_profile_encode(&p, 12, b);
    TEST_ASSERT_EQUAL_INT(1, cc_profile_decode(b, CC_PROFILE_BASE_LEN, &r, &seq));
    TEST_ASSERT_EQUAL_UINT8(CC_THEME_DARK, r.theme);
    TEST_ASSERT_EQUAL_UINT16(p.max_hr, r.max_hr);
    /* a new record read by the old decoder rules: magic, length >= 13, CRC over bytes 0..8 at 9 */
    TEST_ASSERT_EQUAL_UINT8('C', b[0]);
    TEST_ASSERT_EQUAL_UINT8('P', b[1]);
    TEST_ASSERT_EQUAL_UINT8(1, b[2]);
    TEST_ASSERT_EQUAL_UINT32(cc_crc32(b, 9), cc_get_u32(b + 9));
    /* a damaged or unknown theme tail loads as dark, max HR untouched */
    b[13] ^= 0x01;
    TEST_ASSERT_EQUAL_INT(1, cc_profile_decode(b, CC_PROFILE_LEN, &r, &seq));
    TEST_ASSERT_EQUAL_UINT8(CC_THEME_DARK, r.theme);
    b[13] = 7;
    cc_put_u32(b + 14, cc_crc32(b, 14));
    TEST_ASSERT_EQUAL_INT(1, cc_profile_decode(b, CC_PROFILE_LEN, &r, &seq));
    TEST_ASSERT_EQUAL_UINT8(CC_THEME_DARK, r.theme);
    /* through the files: an old record on the card, then a theme save keeps max HR and alternates */
    memfs_reset(fs);
    cc_profile_defaults(&p);
    p.max_hr = 181;
    cc_profile_encode(&p, 3, b);
    memfs_put(fs, CC_PROFILE_A, b, CC_PROFILE_BASE_LEN);
    cc_slots_t sl;
    TEST_ASSERT_EQUAL_INT(1, cc_profile_load(fs, &r, &sl));
    TEST_ASSERT_EQUAL_UINT8(CC_THEME_DARK, r.theme);
    r.theme = CC_THEME_LIGHT;
    TEST_ASSERT_EQUAL_INT(0, cc_profile_save(fs, &r, &sl));
    cc_slots_t l2;
    TEST_ASSERT_EQUAL_INT(1, cc_profile_load(fs, &p, &l2));
    TEST_ASSERT_EQUAL_UINT8(CC_THEME_LIGHT, p.theme);
    TEST_ASSERT_EQUAL_UINT16(181, p.max_hr);
}

/* The ANT+ flag rides in a second tail (settings.h, QUESTIONS Q61): default off, round trip, and every
   compatibility direction. */
static void test_profile_ant_compat(void)
{
    cc_profile_t p, r;
    uint8_t b[64];
    uint32_t seq;
    cc_profile_defaults(&p);
    TEST_ASSERT_EQUAL_UINT8(0, p.ant_on);
    TEST_ASSERT_EQUAL_UINT(23, CC_PROFILE_LEN);
    for (uint8_t on = 0; on <= 1; on++) {
        p.ant_on = on;
        p.theme = CC_THEME_LIGHT;
        p.max_hr = 171;
        TEST_ASSERT_EQUAL_UINT(23, cc_profile_encode(&p, 20, b));
        TEST_ASSERT_EQUAL_INT(1, cc_profile_decode(b, 23, &r, &seq));
        TEST_ASSERT_EQUAL_UINT8(on, r.ant_on);
        TEST_ASSERT_EQUAL_UINT8(CC_THEME_LIGHT, r.theme);
        TEST_ASSERT_EQUAL_UINT16(171, r.max_hr);
        TEST_ASSERT_EQUAL_UINT32(20, seq);
    }
    /* an on record, then older lengths: 13 and 18 bytes load with ANT off */
    p.ant_on = 1;
    cc_profile_encode(&p, 20, b);
    TEST_ASSERT_EQUAL_INT(1, cc_profile_decode(b, CC_PROFILE_BASE_LEN, &r, &seq));
    TEST_ASSERT_EQUAL_UINT8(0, r.ant_on);
    TEST_ASSERT_EQUAL_INT(1, cc_profile_decode(b, CC_PROFILE_THEME_LEN, &r, &seq));
    TEST_ASSERT_EQUAL_UINT8(0, r.ant_on);
    TEST_ASSERT_EQUAL_UINT8(CC_THEME_LIGHT, r.theme); /* the theme tail still reads */
    for (size_t n = CC_PROFILE_THEME_LEN; n < CC_PROFILE_LEN; n++) { /* a cut tail is off, theme kept */
        TEST_ASSERT_EQUAL_INT(1, cc_profile_decode(b, n, &r, &seq));
        TEST_ASSERT_EQUAL_UINT8(0, r.ant_on);
        TEST_ASSERT_EQUAL_UINT8(CC_THEME_LIGHT, r.theme);
    }
    /* old firmware (theme only) reads the new record: base CRC and theme tail CRC unchanged by the new tail */
    TEST_ASSERT_EQUAL_UINT32(cc_crc32(b, 9), cc_get_u32(b + 9));
    TEST_ASSERT_EQUAL_UINT32(cc_crc32(b, 14), cc_get_u32(b + 14));
    TEST_ASSERT_EQUAL_UINT8(CC_THEME_LIGHT, b[13]);
    /* a damaged ANT tail (flag or CRC byte flipped) loads as off and keeps the theme and max HR */
    for (int i = 18; i < 23; i++) {
        cc_profile_encode(&p, 20, b);
        b[i] ^= 0x01;
        TEST_ASSERT_EQUAL_INT(1, cc_profile_decode(b, 23, &r, &seq));
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, r.ant_on, "damaged tail read as on");
        TEST_ASSERT_EQUAL_UINT8(CC_THEME_LIGHT, r.theme);
        TEST_ASSERT_EQUAL_UINT16(171, r.max_hr);
    }
    /* an unknown flag value with a good CRC is off */
    cc_profile_encode(&p, 20, b);
    b[18] = 2;
    cc_put_u32(b + 19, cc_crc32(b, 19));
    TEST_ASSERT_EQUAL_INT(1, cc_profile_decode(b, 23, &r, &seq));
    TEST_ASSERT_EQUAL_UINT8(0, r.ant_on);
    /* a damaged theme tail: dark, and (CRC covers 0..18) ANT off, max HR untouched */
    cc_profile_encode(&p, 20, b);
    b[13] ^= 0x01;
    TEST_ASSERT_EQUAL_INT(1, cc_profile_decode(b, 23, &r, &seq));
    TEST_ASSERT_EQUAL_UINT8(CC_THEME_DARK, r.theme);
    TEST_ASSERT_EQUAL_UINT8(0, r.ant_on);
    TEST_ASSERT_EQUAL_UINT16(171, r.max_hr);
    /* through the files: an 18-byte theme record on the card loads ANT off; saving ANT on keeps theme and
       max HR and survives a reload; alternates between the two slots */
    memfs_reset(fs);
    cc_profile_defaults(&p);
    p.max_hr = 166;
    p.theme = CC_THEME_LIGHT;
    cc_profile_encode(&p, 3, b);
    memfs_put(fs, CC_PROFILE_A, b, CC_PROFILE_THEME_LEN);
    cc_slots_t sl;
    TEST_ASSERT_EQUAL_INT(1, cc_profile_load(fs, &r, &sl));
    TEST_ASSERT_EQUAL_UINT8(0, r.ant_on);
    r.ant_on = 1;
    TEST_ASSERT_EQUAL_INT(0, cc_profile_save(fs, &r, &sl));
    cc_slots_t l2;
    TEST_ASSERT_EQUAL_INT(1, cc_profile_load(fs, &p, &l2));
    TEST_ASSERT_EQUAL_UINT8(1, p.ant_on);
    TEST_ASSERT_EQUAL_UINT8(CC_THEME_LIGHT, p.theme);
    TEST_ASSERT_EQUAL_UINT16(166, p.max_hr);
    TEST_ASSERT_EQUAL_INT64(CC_PROFILE_LEN, memfs_file_size(fs, CC_PROFILE_B));
    /* the settings record itself is untouched: still 39 bytes */
    cc_settings_t s;
    cc_settings_defaults(&s);
    TEST_ASSERT_EQUAL_UINT(39, cc_settings_encode(&s, 1, b));
}

static void test_profile_power_cut_every_byte(void)
{
    for (int cut = 0; cut <= CC_PROFILE_LEN + 1; cut++) {
        memfs_reset(fs);
        cc_profile_t p, r;
        cc_slots_t sl;
        cc_profile_load(fs, &p, &sl);
        p.max_hr = 180; cc_profile_save(fs, &p, &sl);
        p.max_hr = 185; cc_profile_save(fs, &p, &sl);
        p.max_hr = 190;
        memfs_cut_after_bytes(fs, cut);
        int rc = cc_profile_save(fs, &p, &sl);
        memfs_power_cycle(fs);
        cc_slots_t l2;
        TEST_ASSERT_EQUAL_INT_MESSAGE(1, cc_profile_load(fs, &r, &l2), "nothing loadable");
        if (cut < CC_PROFILE_LEN) {
            /* unsynced bytes are lost at power-off: a torn write, tail included, leaves the old record */
            TEST_ASSERT_NOT_EQUAL(0, rc);
            TEST_ASSERT_EQUAL_UINT16_MESSAGE(185, r.max_hr, "previous max HR lost");
        } else {
            TEST_ASSERT_EQUAL_UINT16(190, r.max_hr);
        }
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_profile_absent_on_an_existing_unit);
    RUN_TEST(test_profile_round_trip_and_alternates);
    RUN_TEST(test_profile_decode_rules);
    RUN_TEST(test_profile_theme_compat);
    RUN_TEST(test_profile_ant_compat);
    RUN_TEST(test_profile_power_cut_every_byte);
    RUN_TEST(test_bonds_one_of_each_kind);
    RUN_TEST(test_defaults_when_empty);
    RUN_TEST(test_alternates_and_newest_wins);
    RUN_TEST(test_seq_wraps);
    RUN_TEST(test_corrupt_both_keeps_files);
    RUN_TEST(test_power_cut_every_byte);
    RUN_TEST(test_bonds);
    RUN_TEST(test_ant_bonds_use_the_existing_format);
    return UNITY_END();
}
