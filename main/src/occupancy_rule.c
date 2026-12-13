#include "occupancy_rule.h"

occupancy_rule_state_t occupancy_rule_init(void)
{
    occupancy_rule_state_t s = {
        .state = OCCUPANCY_UNKNOWN,
        .below_threshold_streak = 0,
    };
    return s;
}

const char *occupancy_to_string(occupancy_t state)
{
    switch (state) {
        case OCCUPANCY_OCCUPIED: return "occupied";
        case OCCUPANCY_FREE:     return "free";
        default:                 return "unknown";
    }
}

bool occupancy_rule_advance(occupancy_rule_state_t *state, float distance_cm)
{
    /* Track the consecutive-below-40cm streak; any reading >= 40cm breaks it,
       whether it lands in the dead zone or clears past the free threshold. */
    if (distance_cm < OCCUPANCY_OCCUPIED_THRESHOLD_CM) {
        state->below_threshold_streak++;
    } else {
        state->below_threshold_streak = 0;
    }

    if (distance_cm > OCCUPANCY_FREE_THRESHOLD_CM) {
        if (state->state != OCCUPANCY_FREE) {
            state->state = OCCUPANCY_FREE;
            return true;
        }
        return false;
    }

    if (state->below_threshold_streak >= OCCUPANCY_OCCUPIED_CONSECUTIVE) {
        if (state->state != OCCUPANCY_OCCUPIED) {
            state->state = OCCUPANCY_OCCUPIED;
            return true;
        }
        return false;
    }

    /* Dead zone (40-60cm), or below 40cm but not yet 2 readings in a row:
       no transition. */
    return false;
}
