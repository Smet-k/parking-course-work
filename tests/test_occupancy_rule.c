/*
 * Standalone unit tests for the occupancy rule (main/src/occupancy_rule.c).
 * No ESP-IDF, no hardware - compiles and runs with plain gcc on a PC:
 *
 *   gcc -std=c11 -Wall -I ../main/include ../main/src/occupancy_rule.c \
 *       test_occupancy_rule.c -o test_occupancy_rule
 *   ./test_occupancy_rule
 */
#include <stdio.h>
#include "occupancy_rule.h"

static int failures = 0;

#define CHECK(cond, desc)                             \
    do {                                               \
        if (cond) {                                    \
            printf("PASS: %s\n", desc);                \
        } else {                                        \
            printf("FAIL: %s\n", desc);                 \
            failures++;                                 \
        }                                                \
    } while (0)

static void test_single_below_threshold_does_not_occupy(void)
{
    occupancy_rule_state_t s = occupancy_rule_init();
    bool t = occupancy_rule_advance(&s, 35.0f);
    CHECK(t == false, "T1a: a single <40cm reading does not transition yet");
    CHECK(s.state == OCCUPANCY_UNKNOWN, "T1a: state stays unknown after 1 reading");
}

static void test_two_consecutive_below_threshold_occupies(void)
{
    occupancy_rule_state_t s = occupancy_rule_init();
    occupancy_rule_advance(&s, 35.0f);
    bool t = occupancy_rule_advance(&s, 32.0f);
    CHECK(t == true, "T1b: the 2nd consecutive <40cm reading transitions");
    CHECK(s.state == OCCUPANCY_OCCUPIED, "T1b: state becomes occupied");
}

static void test_dead_zone_does_not_transition_from_unknown(void)
{
    occupancy_rule_state_t s = occupancy_rule_init();
    bool t = occupancy_rule_advance(&s, 50.0f);
    CHECK(t == false, "T2a: dead-zone (40-60cm) reading does not transition from unknown");
    CHECK(s.state == OCCUPANCY_UNKNOWN, "T2a: state remains unknown in the dead zone");
}

static void test_dead_zone_does_not_clear_occupied(void)
{
    occupancy_rule_state_t s = occupancy_rule_init();
    occupancy_rule_advance(&s, 32.0f);
    occupancy_rule_advance(&s, 32.0f); /* now occupied */
    bool t = occupancy_rule_advance(&s, 48.0f); /* dead zone */
    CHECK(t == false, "T2b: dead-zone reading does not clear an occupied spot");
    CHECK(s.state == OCCUPANCY_OCCUPIED, "T2b: state remains occupied through the dead zone");
}

static void test_single_above_threshold_frees_immediately(void)
{
    occupancy_rule_state_t s = occupancy_rule_init();
    occupancy_rule_advance(&s, 32.0f);
    occupancy_rule_advance(&s, 32.0f); /* occupied */
    bool t = occupancy_rule_advance(&s, 70.0f);
    CHECK(t == true, "T3: a single >60cm reading transitions to free (asymmetric rule)");
    CHECK(s.state == OCCUPANCY_FREE, "T3: state becomes free");
}

static void test_boundary_equality_does_not_trigger(void)
{
    occupancy_rule_state_t s = occupancy_rule_init();
    occupancy_rule_advance(&s, 40.0f); /* == 40, not < 40 */
    occupancy_rule_advance(&s, 40.0f);
    CHECK(s.state == OCCUPANCY_UNKNOWN, "T4a: exactly 40.0cm never counts toward the occupied streak");

    occupancy_rule_state_t s2 = occupancy_rule_init();
    occupancy_rule_advance(&s2, 32.0f);
    occupancy_rule_advance(&s2, 32.0f); /* occupied */
    occupancy_rule_advance(&s2, 60.0f); /* == 60, not > 60 */
    CHECK(s2.state == OCCUPANCY_OCCUPIED, "T4b: exactly 60.0cm does not clear occupied");
}

static void test_broken_streak_resets_counter(void)
{
    occupancy_rule_state_t s = occupancy_rule_init();
    occupancy_rule_advance(&s, 35.0f);          /* streak = 1 */
    occupancy_rule_advance(&s, 50.0f);          /* dead zone: streak resets to 0 */
    bool t = occupancy_rule_advance(&s, 35.0f); /* streak = 1 again, not 2 */
    CHECK(t == false, "T5: a dead-zone reading breaks the consecutive-below-40 streak");
    CHECK(s.state == OCCUPANCY_UNKNOWN, "T5: still unknown, since the streak had to restart");
}

static void test_repeated_occupied_does_not_republish(void)
{
    occupancy_rule_state_t s = occupancy_rule_init();
    occupancy_rule_advance(&s, 32.0f);
    occupancy_rule_advance(&s, 32.0f);          /* occupied, transition = true */
    bool t = occupancy_rule_advance(&s, 30.0f); /* still well below 40 */
    CHECK(t == false, "T6: staying occupied on further <40cm readings does not re-fire");
}

int main(void)
{
    test_single_below_threshold_does_not_occupy();
    test_two_consecutive_below_threshold_occupies();
    test_dead_zone_does_not_transition_from_unknown();
    test_dead_zone_does_not_clear_occupied();
    test_single_above_threshold_frees_immediately();
    test_boundary_equality_does_not_trigger();
    test_broken_streak_resets_counter();
    test_repeated_occupied_does_not_republish();

    if (failures == 0) {
        printf("\nAll tests passed.\n");
        return 0;
    }
    printf("\n%d test(s) FAILED.\n", failures);
    return 1;
}
