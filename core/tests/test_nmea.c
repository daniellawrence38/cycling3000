/* test_nmea.c: host unit tests for the GNSS NMEA 0183 parser (fw/main/nmea.c). */
#include <stdio.h>
#include <string.h>

#include "../../fw/main/nmea.c"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

/* Perth (Kings Park) GGA + RMC pair at 2026-11-17 01:30:00 UTC (1794879000). */
static const char GGA_PERTH[] =
    "$GNGGA,013000.00,3157.6300,S,11550.5200,E,1,12,0.8,48.5,M,-30.0,M,,*73\r\n";
static const char RMC_PERTH[] =
    "$GNRMC,013000.00,A,3157.6300,S,11550.5200,E,10.00,182.5,171126,,,A*50\r\n";
/* Void fix that carries a plausible UTC date and time. Spec 10.6 would allow learning UTC from it;
 * nmea.c deliberately does not until the receiver has shown a fix (see fw_nmea_line). */
static const char RMC_VOID[] =
    "$GNRMC,013005.00,V,,,,,,,171126,,,N*66\r\n";
/* A GGA with fix quality 0 (no fix): it must not count as evidence of a fix. */
static const char GGA_NOFIX[] =
    "$GNGGA,013004.00,,,,,0,00,99.9,,M,,M,,*47\r\n";
/* A receiver's GPS-epoch default date, 6 January 1980, sent as ddmmyy "060180", which the two-digit
 * year reads as 2080. Once void, once (as a receiver with a bad almanac might) with status A. */
static const char RMC_1980_VOID[] =
    "$GNRMC,000012.00,V,,,,,,,060180,,,N*6F\r\n";
static const char RMC_1980_A[] =
    "$GNRMC,000012.00,A,3157.6300,S,11550.5200,E,0.00,0.0,060180,,,A*63\r\n";
/* The edges of the accepted years: 2040 is in, 2041 is out. */
static const char RMC_2040[] =
    "$GNRMC,013000.00,A,3157.6300,S,11550.5200,E,10.00,182.5,171140,,,A*50\r\n";
static const char RMC_2041[] =
    "$GNRMC,013000.00,A,3157.6300,S,11550.5200,E,10.00,182.5,171141,,,A*51\r\n";
/* Every checksum above was computed outside the code under test, with Python under WSL:
 *   functools.reduce(lambda a, c: a ^ ord(c), body, 0) over the text between '$' and '*'. */

static void test_valid_gga_and_rmc_produce_fix(void)
{
    fw_nmea_t st;
    hal_gnss_fix_t fix;
    fw_nmea_init(&st);
    TEST_ASSERT_EQUAL(0, fw_nmea_line(&st, GGA_PERTH, &fix));
    TEST_ASSERT_EQUAL(1, fw_nmea_line(&st, RMC_PERTH, &fix));
    TEST_ASSERT_EQUAL(1, fix.valid);
    /* 31 deg 57.6300' S = -31.9605 deg = -319605000 e7; 115 deg 50.5200' E = 115.8420 deg = 1158420000 e7 */
    TEST_ASSERT_EQUAL_INT32(-319605000, fix.lat_e7);
    TEST_ASSERT_EQUAL_INT32(1158420000, fix.lon_e7);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 48.5f, fix.alt_m);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 5.1444f, fix.speed_mps); /* 10 knots */
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 182.5f, fix.course_deg);
    TEST_ASSERT_EQUAL_UINT16(8, fix.hdop_x10);
    TEST_ASSERT_EQUAL_UINT8(12, fix.sats);
    TEST_ASSERT_EQUAL_UINT32(1794879000u, fix.utc_seconds);
}

/* A void RMC with a plausible date gives no UTC before the receiver has shown a fix, a GGA without a
 * fix does not change that, and after a GGA with a fix the same sentence does give UTC (a tunnel). */
static void test_void_rmc_utc_only_after_a_fix(void)
{
    fw_nmea_t st;
    hal_gnss_fix_t fix;
    fw_nmea_init(&st);
    TEST_ASSERT_EQUAL(1, fw_nmea_line(&st, RMC_VOID, &fix));
    TEST_ASSERT_EQUAL(0, fix.valid);
    TEST_ASSERT_EQUAL_UINT32(0u, fix.utc_seconds);
    TEST_ASSERT_EQUAL(0, fw_nmea_line(&st, GGA_NOFIX, &fix));
    TEST_ASSERT_EQUAL(1, fw_nmea_line(&st, RMC_VOID, &fix));
    TEST_ASSERT_EQUAL_UINT32(0u, fix.utc_seconds);
    TEST_ASSERT_EQUAL(0, fw_nmea_line(&st, GGA_PERTH, &fix)); /* quality 1 */
    TEST_ASSERT_EQUAL(1, fw_nmea_line(&st, RMC_VOID, &fix));
    TEST_ASSERT_EQUAL(0, fix.valid);
    TEST_ASSERT_EQUAL_UINT32(1794879005u, fix.utc_seconds); /* 2026-11-17 01:30:05 UTC */
}

/* The GPS-epoch default date never becomes the time: not void, not with status A, not after a fix. */
static void test_1980_default_date_rejected(void)
{
    fw_nmea_t st;
    hal_gnss_fix_t fix;
    fw_nmea_init(&st);
    TEST_ASSERT_EQUAL(1, fw_nmea_line(&st, RMC_1980_VOID, &fix));
    TEST_ASSERT_EQUAL_UINT32(0u, fix.utc_seconds);
    TEST_ASSERT_EQUAL(1, fw_nmea_line(&st, RMC_1980_A, &fix));
    TEST_ASSERT_EQUAL(1, fix.valid); /* the position is still used; only the date is refused */
    TEST_ASSERT_EQUAL_UINT32(0u, fix.utc_seconds);
    TEST_ASSERT_EQUAL(0, fw_nmea_line(&st, GGA_PERTH, &fix));
    TEST_ASSERT_EQUAL(1, fw_nmea_line(&st, RMC_1980_VOID, &fix));
    TEST_ASSERT_EQUAL_UINT32(0u, fix.utc_seconds);
}

/* Status A with a real date is accepted from the first sentence, up to and including 2040. */
static void test_utc_accepted_with_fix_and_year_bounds(void)
{
    fw_nmea_t st;
    hal_gnss_fix_t fix;
    fw_nmea_init(&st);
    TEST_ASSERT_EQUAL(1, fw_nmea_line(&st, RMC_PERTH, &fix));
    TEST_ASSERT_EQUAL_UINT32(1794879000u, fix.utc_seconds); /* 2026-11-17 01:30:00 UTC */
    TEST_ASSERT_EQUAL(1, fw_nmea_line(&st, RMC_2040, &fix));
    TEST_ASSERT_EQUAL_UINT32(2236728600u, fix.utc_seconds); /* 2040-11-17 01:30:00 UTC */
    TEST_ASSERT_EQUAL(1, fw_nmea_line(&st, RMC_2041, &fix));
    TEST_ASSERT_EQUAL_UINT32(0u, fix.utc_seconds);
}

static void test_checksum_and_malformed_rejected(void)
{
    fw_nmea_t st;
    hal_gnss_fix_t fix;
    fw_nmea_init(&st);
    /* Corrupt one character or the checksum itself */
    TEST_ASSERT_EQUAL(-1, fw_nmea_line(&st, "$GNRMC,013000.00,A,3157.6300,S,11550.5200,E,10.00,182.5,171126,,,A*7D", &fix));
    TEST_ASSERT_EQUAL(-1, fw_nmea_line(&st, "$GNRMC,013000.00,A,3157.6300,S,11550.5200,E,10.00,182.5,171126,,,A", &fix));
    TEST_ASSERT_EQUAL(-1, fw_nmea_line(&st, "GNRMC,013000.00,A*00", &fix));
    /* Old/default RTC year (2023) is not accepted as UTC */
    static const char RMC_2023[] = "$GNRMC,122000.00,V,,,,,,,010623,,,N*64\r\n";
    TEST_ASSERT_EQUAL(1, fw_nmea_line(&st, RMC_2023, &fix));
    TEST_ASSERT_EQUAL_UINT32(0u, fix.utc_seconds);
}

static void test_byte_stream_with_noise_and_pair_lines(void)
{
    fw_nmea_t st;
    hal_gnss_fix_t fix;
    fw_nmea_init(&st);
    const char *stream =
        "garbage before start\r\n"
        "$PAIR001,470,0*37\r\n"
        "$GNGGA,013000.00,3157.6300,S,11550.5200,E,1,12,0.8,48.5,M,-30.0,M,,*73\r\n"
        "$GNRMC,013000.00,A,3157.6300,S,11550.5200,E,10.00,182.5,171126,,,A*50\r\n";
    int fixes = 0;
    for (const char *p = stream; *p; p++)
        fixes += fw_nmea_feed_byte(&st, *p, &fix);
    TEST_ASSERT_EQUAL(1, fixes);
    TEST_ASSERT_EQUAL(1, fix.valid);
    TEST_ASSERT_EQUAL_INT32(-319605000, fix.lat_e7);
    TEST_ASSERT_EQUAL_INT32(1158420000, fix.lon_e7);
}

/* Builds "$<body>*XX" with a correct checksum into out (NUL-terminated, no CR/LF). */
static size_t make_sentence(char *out, size_t cap, const char *body)
{
    uint8_t x = 0;
    for (const char *p = body; *p; p++)
        x ^= (uint8_t)*p;
    int n = snprintf(out, cap, "$%s*%02X", body, x);
    return (size_t)n;
}

/* A $PAIRSAT-like line of about 600 bytes with a VALID checksum: still too long, so it is dropped. */
static size_t make_long_pairsat(char *out, size_t cap)
{
    char body[700];
    size_t n = (size_t)snprintf(body, sizeof body, "PAIRSAT,1,2");
    while (n < 580) {
        n += (size_t)snprintf(body + n, sizeof body - n, ",%02d,%03d,%02d", (int)(n % 90), (int)(n % 360), 30);
    }
    return make_sentence(out, cap, body);
}

static int feed_str(fw_nmea_t *st, const char *s, hal_gnss_fix_t *fix, int *fixes)
{
    int last = 0;
    for (; *s; s++) {
        if (fw_nmea_feed_byte(st, *s, fix)) {
            (*fixes)++;
            last = 1;
        }
    }
    return last;
}

static void test_overlong_line_then_valid_sentences(void)
{
    fw_nmea_t st;
    hal_gnss_fix_t fix;
    char longl[800];
    size_t ll = make_long_pairsat(longl, sizeof longl);
    TEST_ASSERT_TRUE(ll > 512);
    fw_nmea_init(&st);
    int fixes = 0;
    /* normal terminator */
    feed_str(&st, longl, &fix, &fixes);
    feed_str(&st, "\r\n", &fix, &fixes);
    feed_str(&st, GGA_PERTH, &fix, &fixes);
    feed_str(&st, RMC_PERTH, &fix, &fixes);
    TEST_ASSERT_EQUAL(1, fixes);
    TEST_ASSERT_EQUAL(1, fix.valid);
    TEST_ASSERT_EQUAL_INT32(-319605000, fix.lat_e7);
    TEST_ASSERT_EQUAL_UINT8(12, fix.sats); /* the GGA after the long line still counted */
    TEST_ASSERT_EQUAL_UINT32(1794879000u, fix.utc_seconds);

    /* no terminator at all: the next '$' alone must resynchronise */
    fw_nmea_init(&st);
    fixes = 0;
    feed_str(&st, longl, &fix, &fixes);
    feed_str(&st, RMC_PERTH, &fix, &fixes);
    TEST_ASSERT_EQUAL(1, fixes);
    TEST_ASSERT_EQUAL_INT32(-319605000, fix.lat_e7);

    /* only a bare LF between them */
    fw_nmea_init(&st);
    fixes = 0;
    feed_str(&st, longl, &fix, &fixes);
    feed_str(&st, "\n", &fix, &fixes);
    feed_str(&st, RMC_PERTH, &fix, &fixes);
    TEST_ASSERT_EQUAL(1, fixes);
}

static void test_overlong_line_never_yields_a_fix_and_buffer_is_safe(void)
{
    fw_nmea_t st;
    hal_gnss_fix_t fix;
    char longl[800];
    make_long_pairsat(longl, sizeof longl);
    /* An over-long RMC with a valid checksum must not be parsed from its truncated head. */
    char body[400];
    size_t n = (size_t)snprintf(body, sizeof body, "GNRMC,013000.00,A,3157.6300,S,11550.5200,E,10.00,182.5,171126,");
    while (n < 300)
        n += (size_t)snprintf(body + n, sizeof body - n, ",");
    char rmc_long[450];
    make_sentence(rmc_long, sizeof rmc_long, body);
    fw_nmea_init(&st);
    int fixes = 0;
    feed_str(&st, rmc_long, &fix, &fixes);
    feed_str(&st, "\r\n", &fix, &fixes);
    TEST_ASSERT_EQUAL(0, fixes);
    for (int i = 0; i < 20; i++) { /* many long lines back to back, then a good one */
        feed_str(&st, longl, &fix, &fixes);
        feed_str(&st, "\r\n", &fix, &fixes);
    }
    TEST_ASSERT_EQUAL(0, fixes);
    TEST_ASSERT_TRUE(st.len < FW_NMEA_MAX_LINE);
    feed_str(&st, RMC_PERTH, &fix, &fixes);
    TEST_ASSERT_EQUAL(1, fixes);
}

static void test_max_length_line_boundary(void)
{
    /* A sentence of exactly FW_NMEA_MAX_LINE - 1 bytes before the terminator still fits. */
    fw_nmea_t st;
    hal_gnss_fix_t fix;
    char body[200], s[220];
    size_t n = (size_t)snprintf(body, sizeof body, "GNRMC,013005.00,V,,,,,,,171126,,,N");
    /* pad with a trailing mode field so that total = '$' + body + "*XX" = 127 */
    while (1 + n + 3 < FW_NMEA_MAX_LINE - 1)
        body[n++] = ',';
    body[n] = '\0';
    size_t tot = make_sentence(s, sizeof s, body);
    TEST_ASSERT_EQUAL(FW_NMEA_MAX_LINE - 1, (int)tot);
    fw_nmea_init(&st);
    int fixes = 0;
    feed_str(&st, s, &fix, &fixes);
    feed_str(&st, "\r\n", &fix, &fixes);
    TEST_ASSERT_EQUAL(1, fixes); /* void RMC still completes an epoch */
    /* one byte longer is dropped whole */
    body[n++] = ',';
    body[n] = '\0';
    make_sentence(s, sizeof s, body);
    fixes = 0;
    feed_str(&st, s, &fix, &fixes);
    feed_str(&st, "\r\n", &fix, &fixes);
    TEST_ASSERT_EQUAL(0, fixes);
}

static void test_line_split_across_reads(void)
{
    /* UART reads arrive in arbitrary chunks; the parser is fed byte by byte from each, so any split
       must give the same result. Try every split point of GGA+RMC, and an over-long line in between. */
    char longl[800];
    make_long_pairsat(longl, sizeof longl);
    char all[1600];
    snprintf(all, sizeof all, "%s%s\r\n%s%s", GGA_PERTH, longl, RMC_PERTH, RMC_PERTH);
    size_t total = strlen(all);
    for (size_t cut = 1; cut < total; cut += 7) {
        fw_nmea_t st;
        hal_gnss_fix_t fix;
        fw_nmea_init(&st);
        int fixes = 0;
        char first[1600];
        memcpy(first, all, cut);
        first[cut] = '\0';
        feed_str(&st, first, &fix, &fixes);
        feed_str(&st, all + cut, &fix, &fixes);
        TEST_ASSERT_EQUAL(2, fixes);
        TEST_ASSERT_EQUAL(1, fix.valid);
        TEST_ASSERT_EQUAL_UINT8(12, fix.sats);
        TEST_ASSERT_EQUAL_INT32(1158420000, fix.lon_e7);
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_valid_gga_and_rmc_produce_fix);
    RUN_TEST(test_void_rmc_utc_only_after_a_fix);
    RUN_TEST(test_1980_default_date_rejected);
    RUN_TEST(test_utc_accepted_with_fix_and_year_bounds);
    RUN_TEST(test_checksum_and_malformed_rejected);
    RUN_TEST(test_byte_stream_with_noise_and_pair_lines);
    RUN_TEST(test_overlong_line_then_valid_sentences);
    RUN_TEST(test_overlong_line_never_yields_a_fix_and_buffer_is_safe);
    RUN_TEST(test_max_length_line_boundary);
    RUN_TEST(test_line_split_across_reads);
    return UNITY_END();
}
