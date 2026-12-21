/* The forecast wind (QUESTIONS Q62): vector interpolation, the wrap through north, expiry and the
 * headwind part. */
#include "cc700/wind.h"
#include "unity.h"

static cc_wind_t w;
static int from;
static int32_t speed, gust;

void setUp(void) { cc_wind_set(&w, 0, 60, 0, NULL); }
void tearDown(void) {}

#define T0 1793000000u

static void test_cardinal_directions(void)
{
    /* wind from north, east, south, west against a rider heading north, then east */
    const int deg[4] = {0, 90, 180, 270};
    const int north[4] = {200, 0, -200, 0}, east[4] = {0, 200, 0, -200};
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_INT32(north[i], cc_wind_head_x10(200, deg[i], 0));
        TEST_ASSERT_EQUAL_INT32(east[i], cc_wind_head_x10(200, deg[i], 90));
    }
    TEST_ASSERT_EQUAL_INT32(141, cc_wind_head_x10(200, 45, 0));
    TEST_ASSERT_EQUAL_INT32(200, cc_wind_head_x10(200, 5, 365));
}

static void test_wrap_through_north(void)
{
    const cc_wind_entry_t e[2] = {{350, 200, 300}, {10, 200, 400}};
    cc_wind_set(&w, T0, 60, 2, e);
    TEST_ASSERT_TRUE(cc_wind_at(&w, T0 + 1800, &from, &speed, &gust));
    TEST_ASSERT_EQUAL_INT(0, from); /* not 180 */
    TEST_ASSERT_INT32_WITHIN(1, 197, speed); /* 200 cos 10: vectors */
    TEST_ASSERT_EQUAL_INT32(350, gust);
    TEST_ASSERT_TRUE(cc_wind_at(&w, T0 + 900, &from, &speed, &gust));
    TEST_ASSERT_INT_WITHIN(1, 355, from);
}

static void test_interpolation(void)
{
    const cc_wind_entry_t e[3] = {{0, 100, 150}, {90, 100, 250}, {90, 300, 350}};
    cc_wind_set(&w, T0, 30, 3, e);
    TEST_ASSERT_TRUE(cc_wind_at(&w, T0, &from, &speed, &gust));
    TEST_ASSERT_EQUAL_INT(0, from);
    TEST_ASSERT_EQUAL_INT32(100, speed);
    TEST_ASSERT_TRUE(cc_wind_at(&w, T0 + 900, &from, &speed, &gust));
    TEST_ASSERT_EQUAL_INT(45, from);
    TEST_ASSERT_INT32_WITHIN(1, 71, speed);
    TEST_ASSERT_EQUAL_INT32(200, gust);
    TEST_ASSERT_TRUE(cc_wind_at(&w, T0 + 2700, &from, &speed, &gust));
    TEST_ASSERT_EQUAL_INT(90, from);
    TEST_ASSERT_EQUAL_INT32(200, speed);
    /* opposite winds cancel half way, without inventing a direction */
    const cc_wind_entry_t o[2] = {{0, 100, 100}, {180, 100, 100}};
    cc_wind_set(&w, T0, 60, 2, o);
    TEST_ASSERT_TRUE(cc_wind_at(&w, T0 + 1800, &from, &speed, &gust));
    TEST_ASSERT_EQUAL_INT32(0, speed);
    TEST_ASSERT_TRUE(from == 0 || from == 180);
}

static void test_expiry_and_clear(void)
{
    const cc_wind_entry_t e[2] = {{0, 100, 150}, {90, 200, 250}};
    TEST_ASSERT_FALSE(cc_wind_at(&w, T0, &from, &speed, &gust));
    cc_wind_set(&w, T0, 60, 2, e);
    TEST_ASSERT_FALSE(cc_wind_at(&w, T0 - 3601, &from, &speed, &gust));
    TEST_ASSERT_TRUE(cc_wind_at(&w, T0 - 3600, &from, &speed, &gust));
    TEST_ASSERT_EQUAL_INT32(100, speed);
    TEST_ASSERT_TRUE(cc_wind_at(&w, T0 + 7200, &from, &speed, &gust));
    TEST_ASSERT_EQUAL_INT32(200, speed);
    TEST_ASSERT_FALSE(cc_wind_at(&w, T0 + 7201, &from, &speed, &gust));
    cc_wind_set(&w, 0, 10, 1, e); /* a t0 near 0 does not underflow */
    TEST_ASSERT_TRUE(cc_wind_at(&w, 0, &from, &speed, &gust));
    cc_wind_set(&w, T0, 0, 0, NULL);
    TEST_ASSERT_FALSE(cc_wind_at(&w, T0, &from, &speed, &gust));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_cardinal_directions);
    RUN_TEST(test_wrap_through_north);
    RUN_TEST(test_interpolation);
    RUN_TEST(test_expiry_and_clear);
    return UNITY_END();
}
