#ifndef OCCUPANCY_RULE_H
#define OCCUPANCY_RULE_H

#include <stdbool.h>

/* Variant 10 thresholds: occupied needs 2 consecutive readings below 40cm;
   free needs a single reading above 60cm; 40-60cm is a dead zone that
   changes nothing. No ESP-IDF dependency here on purpose - this file is
   plain C so the rule can be unit-tested on its own, without hardware. */
#define OCCUPANCY_OCCUPIED_THRESHOLD_CM 40.0f
#define OCCUPANCY_FREE_THRESHOLD_CM     60.0f
#define OCCUPANCY_OCCUPIED_CONSECUTIVE  2

typedef enum {
    OCCUPANCY_UNKNOWN = 0,
    OCCUPANCY_OCCUPIED,
    OCCUPANCY_FREE,
} occupancy_t;

typedef struct {
    occupancy_t state;
    int below_threshold_streak; /* consecutive validated readings < 40cm */
} occupancy_rule_state_t;

occupancy_rule_state_t occupancy_rule_init(void);

const char *occupancy_to_string(occupancy_t state);

/*
 * Pure function: advances the hysteresis state machine with one new reading.
 * The caller must only pass already-validated readings (no timeouts/-1, no
 * duplicate events) - this function assumes `distance_cm` is a real,
 * non-negative measurement.
 *
 * Returns true if state->state actually changed (a transition happened,
 * i.e. an "action" in the methodology's terms); false if the reading fell
 * in the dead zone, didn't yet reach the consecutive-reading requirement,
 * or simply repeated the current state.
 */
bool occupancy_rule_advance(occupancy_rule_state_t *state, float distance_cm);

#endif // OCCUPANCY_RULE_H
