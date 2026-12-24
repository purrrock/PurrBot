#include "brain.h"

#define BOOT_TIMEOUT_MS  120000u
#define SILENT_MS        2000u
#define RESTART_MS       30000u
#define POWER_OFF_MS     5000u
#define SHUTDOWN_MS      20000u
#define STABLE_MS        600000u /* после этого счётчик перезапусков обнуляется */
#define MAX_RESTARTS     3

static brain_state_t state;
static uint32_t since;     /* вход в состояние */
static uint32_t last_beat; /* последний засчитанный H */
static int last_seq;       /* -1 - ещё не было */
static int restarts;

static void enter(brain_state_t next, uint32_t now)
{
    state = next;
    since = now;
}

static void restart(uint32_t now)
{
    if (restarts >= MAX_RESTARTS) {
        enter(BRAIN_FAILED, now);
    } else {
        restarts++;
        enter(BRAIN_RESTART, now);
    }
}

void brain_init(uint32_t now)
{
    restarts = 0;
    last_seq = -1;
    enter(BRAIN_BOOT, now);
}

void brain_heartbeat(uint8_t seq, int alive, uint32_t now)
{
    if (state != BRAIN_BOOT && state != BRAIN_OK && state != BRAIN_SILENT) {
        return;
    }
    if (seq == last_seq) {
        return;
    }
    last_seq = seq;
    last_beat = now;
    if (!alive) {
        enter(BRAIN_SHUTDOWN, now);
    } else if (state != BRAIN_OK) {
        enter(BRAIN_OK, now);
    }
}

void brain_update(uint32_t now)
{
    switch (state) {
    case BRAIN_BOOT:
        if (now - since >= BOOT_TIMEOUT_MS) restart(now);
        break;
    case BRAIN_OK:
        if (now - last_beat >= SILENT_MS) {
            enter(BRAIN_SILENT, now);
        } else if (now - since >= STABLE_MS) {
            restarts = 0;
        }
        break;
    case BRAIN_SILENT:
        if (now - last_beat >= RESTART_MS) restart(now);
        break;
    case BRAIN_RESTART:
        if (now - since >= POWER_OFF_MS) {
            last_seq = -1; /* программа начнёт счёт заново */
            enter(BRAIN_BOOT, now);
        }
        break;
    case BRAIN_SHUTDOWN:
        if (now - since >= SHUTDOWN_MS) enter(BRAIN_OFF, now);
        break;
    default:
        break;
    }
}

brain_state_t brain_state(void)
{
    return state;
}

bool brain_powered(void)
{
    return state != BRAIN_RESTART && state != BRAIN_FAILED && state != BRAIN_OFF;
}
