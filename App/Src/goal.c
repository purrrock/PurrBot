#include "goal.h"

#include "encoders.h"
#include "imu.h"
#include "log.h"
#include "safety.h"
#include "speed.h"

static enum { KIND_TURN, KIND_MOVE } kind;
static goal_status_t status;
static goal_status_t result;  /* итог, пока идёт выбег */
static bool settling;
static uint8_t id;
static bool remote_link;      /* цель пришла от "мозга" */
static int dir;               /* 1 - против часовой или вперёд */
static int32_t target;        /* сотые градуса или мм, по модулю */
static int32_t progress;      /* то же, в сторону цели */
static int32_t last_yaw, heading;
static uint32_t base[ENC_COUNT];
static uint32_t pulses_seen, pulse_ms;
static int cmd;
static uint32_t started, settle_since, limit_ms, beat_ms;

static int32_t clamp(int32_t v, int32_t low, int32_t high)
{
    return v < low ? low : (v > high ? high : v);
}

static void measure(void)
{
    if (kind == KIND_TURN) {
        int32_t yaw = imu_yaw_cdeg();
        int32_t delta = yaw - last_yaw;

        last_yaw = yaw;
        /* Большой скачок - это обнуление курса, а не поворот. */
        if (delta > -3000 && delta < 3000) {
            progress += dir * delta;
        }
    } else {
        uint32_t sum = encoders_count(ENC_LEFT) - base[ENC_LEFT]
                       + encoders_count(ENC_RIGHT) - base[ENC_RIGHT];

        progress = (int32_t)((uint64_t)sum * GOAL_UM_PER_PULSE / 2000u);
    }
}

static void finish(goal_status_t how, uint32_t now)
{
    if (safety_moving() && safety_source() == SRC_BRAIN) {
        safety_stop("goal");
    }
    result = how;
    settling = true;
    settle_since = now;
}

static void report(void)
{
    status = result;
    settling = false;
    log_printf("goal %u: status=%d done=%d\r\n", (unsigned)id, (int)status,
               goal_done());
}

/* Почему safety не даёт ехать. */
static goal_status_t stop_reason(void)
{
    if (safety_reacting() || (kind == KIND_MOVE && dir > 0 && safety_blocked_ahead())) {
        return GOAL_BLOCKED;
    }
    return safety_stalled() ? GOAL_STALL : GOAL_CANCELLED;
}

static bool drive(void)
{
    int left, right;

    if (kind == KIND_TURN) {
        int v = target - progress > GOAL_SLOW_CDEG ? GOAL_TURN_CMD : GOAL_TURN_SLOW;

        left = -dir * v;
        right = dir * v;
    } else {
        int32_t corr = 0;

        /* Держим курс по гироскопу; без него едем как есть. */
        if (imu_calibrated()) {
            corr = clamp((heading - imu_yaw_cdeg()) * 15 / 100, -150, 150) / 10 * 10;
        }
        left = dir * cmd - (int)corr;
        right = dir * cmd + (int)corr;
    }
    return safety_drive(SRC_BRAIN, left, right);
}

static void start(uint32_t now)
{
    status = GOAL_RUNNING;
    settling = false;
    progress = 0;
    started = pulse_ms = beat_ms = now;
    pulses_seen = 0;
    last_yaw = heading = imu_yaw_cdeg();
    base[ENC_LEFT] = encoders_count(ENC_LEFT);
    base[ENC_RIGHT] = encoders_count(ENC_RIGHT);

    if (kind == KIND_TURN && !imu_calibrated()) {
        result = GOAL_NO_SENSOR;
        report();
    } else if (!drive()) {
        result = stop_reason();
        report();
    }
}

/* Повтор того же id - это повтор кадра: ничего не делаем. */
static bool accept(uint8_t new_id, bool from_brain, uint32_t now)
{
    if (status != GOAL_NONE && new_id == id) {
        return false;
    }
    if (status == GOAL_RUNNING && !settling) {
        finish(GOAL_CANCELLED, now);
    }
    id = new_id;
    remote_link = from_brain;
    if (safety_moving() && safety_source() == SRC_TERMINAL && !from_brain) {
        safety_stop("goal");
    }
    return true;
}

void goal_turn(uint8_t new_id, int deg, bool from_brain, uint32_t now)
{
    if (!accept(new_id, from_brain, now)) {
        return;
    }
    kind = KIND_TURN;
    dir = deg < 0 ? -1 : 1;
    target = (int32_t)deg * dir * 100;
    limit_ms = 2000u + (uint32_t)(target / 100) * 30u;
    if (limit_ms > GOAL_MAX_MS) {
        limit_ms = GOAL_MAX_MS;
    }
    if (deg == 0) {
        progress = 0;
        status = GOAL_DONE;
        settling = false;
        return;
    }
    start(now);
}

void goal_move(uint8_t new_id, int cm, int cm_s, bool from_brain, uint32_t now)
{
    if (!accept(new_id, from_brain, now)) {
        return;
    }
    kind = KIND_MOVE;
    dir = cm < 0 ? -1 : 1;
    target = (int32_t)cm * dir * 10;
    int32_t mm_s = (cm_s > 0 ? cm_s : GOAL_DEFAULT_CM_S) * 10;
    cmd = (int)clamp(mm_s * 1000 / GOAL_MAX_MM_S, GOAL_MIN_CMD, 1000);
    limit_ms = 2000u + (uint32_t)(target * 2000 / (cmd * GOAL_MAX_MM_S / 1000));
    if (limit_ms > GOAL_MAX_MS) {
        limit_ms = GOAL_MAX_MS;
    }
    if (cm == 0) {
        progress = 0;
        status = GOAL_DONE;
        settling = false;
        return;
    }
    if (cm < -GOAL_BACK_MAX_CM) {
        progress = 0;
        result = GOAL_REJECTED;
        report();
        return;
    }
    start(now);
}

void goal_heartbeat(uint32_t now)
{
    beat_ms = now;
}

void goal_cancel(void)
{
    if (status == GOAL_RUNNING) {
        if (!settling) {
            finish(GOAL_CANCELLED, started);
        }
        report();
    }
}

void goal_update(uint32_t now)
{
    if (status != GOAL_RUNNING) {
        return;
    }
    measure();
    if (settling) {
        if (now - settle_since >= GOAL_SETTLE_MS) {
            report();
        }
        return;
    }
    /* safety уже остановил или моторы забрал более приоритетный источник. */
    if (!safety_moving() || safety_source() != SRC_BRAIN) {
        result = stop_reason();
        settling = true;
        settle_since = now;
        return;
    }

    int32_t lead = kind == KIND_TURN ? GOAL_TURN_LEAD_CDEG : GOAL_MOVE_LEAD_MM;
    if (lead > target / 2) {
        lead = target / 2;
    }
    if (kind == KIND_MOVE) {
        uint32_t pulses = encoders_count(ENC_LEFT) + encoders_count(ENC_RIGHT);

        if (pulses != pulses_seen) {
            pulses_seen = pulses;
            pulse_ms = now;
        }
    }

    if (progress >= target - lead) {
        finish(GOAL_DONE, now);
    } else if (remote_link && now - beat_ms >= GOAL_LINK_MS) {
        finish(GOAL_CANCELLED, now);
    } else if (now - started >= limit_ms) {
        finish(GOAL_TIMEOUT, now);
    } else if (kind == KIND_MOVE && now - pulse_ms >= GOAL_NO_PULSE_MS) {
        finish(GOAL_STALL, now);
    } else if (!drive()) {
        finish(stop_reason(), now);
    }
}

bool goal_active(void)
{
    return status == GOAL_RUNNING && !settling;
}

uint8_t goal_id(void)
{
    return id;
}

goal_status_t goal_status(void)
{
    return status;
}

int goal_done(void)
{
    return (int)(dir * progress / (kind == KIND_TURN ? 100 : 10));
}
