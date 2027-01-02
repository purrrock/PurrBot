/*
 * Тесты протокола и контроля пульса на компьютере:
 * gcc -Wall -Wextra -IApp/Inc Tests/test_link.c App/Src/proto.c App/Src/brain.c -o test_link
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "brain.h"
#include "proto.h"

static proto_parser_t parser;

static bool feed(const char *s, msg_t *m)
{
    bool got = false;

    while (*s) got |= proto_feed(&parser, *s++, m);
    return got;
}

static bool feed_body(const char *body, msg_t *m)
{
    char frame[PROTO_MAX_FRAME + 1];

    assert(proto_frame(frame, sizeof frame, body) > 0);
    return feed(frame, m);
}

static void test_proto(void)
{
    msg_t m;

    assert(proto_crc8("123456789", 9) == 0xF4);
    assert(feed("$17,H,1*C7\n", &m));
    assert(m.type == MSG_HEARTBEAT && m.seq == 17 && m.state == 1);
    assert(!feed("$17,H,1*C8\n", &m));
    assert(feed_body("1,M,-1000,500", &m));
    assert(m.type == MSG_MOTORS && m.left == -1000 && m.right == 500);
    assert(feed_body("2,S", &m) && m.type == MSG_STOP);

    assert(feed_body("4,B,4", &m) && m.type == MSG_SOUND && m.sound == 4);
    assert(!feed_body("4,B,0", &m));
    assert(!feed_body("4,B,5", &m));
    assert(feed_body("5,W,2", &m) && m.type == MSG_TAIL && m.tail == 2);
    assert(!feed_body("5,W,3", &m));
    assert(!feed_body("5,W,-1", &m));
    assert(!feed_body("5,W", &m));
    assert(!feed_body("3,M,1001,0", &m));
    assert(!feed_body("3,M,1", &m));
    assert(!feed_body("3,M,1,2,3", &m));
    assert(!feed_body("256,S", &m));
    assert(!feed_body("3,X", &m));

    /* Мусор и оборванный кадр не мешают следующему; \r допустим. */
    assert(feed("noise$1,M,5$17,H,1*C7\r\n", &m));
    for (int i = 0; i < 200; i++) assert(!proto_feed(&parser, i ? 'x' : '$', &m));
    assert(feed("$17,H,1*C7\n", &m));
}

/* Самый длинный кадр T помещается в PROTO_MAX_FRAME. */
static void test_longest_telemetry(void)
{
    char frame[PROTO_MAX_FRAME + 1];
    const char *body = "255,T,3,1,65535,4294967295,4294967295,O,1,1,7,3,"
                       "-17999,1,1,255,8,-9999,255,2000,2000,2000";

    assert(proto_frame(frame, sizeof frame, body) > 0);
}

static uint32_t now;
static uint8_t seq;

static void run(uint32_t ms)
{
    for (; ms >= 10; ms -= 10) {
        now += 10;
        brain_update(now);
    }
}

static void beat(void) { brain_heartbeat(seq++, 1, now); }

static void test_brain(void)
{
    now = 0xFFFFF000u; /* заодно переполнение счётчика миллисекунд */
    brain_init(now);
    assert(brain_state() == BRAIN_BOOT && brain_powered());
    run(100000);
    beat();
    assert(brain_state() == BRAIN_OK);

    /* Молчание 2 с; повтор seq не считается. */
    run(1990);
    assert(brain_state() == BRAIN_OK);
    brain_heartbeat((uint8_t)(seq - 1), 1, now);
    run(10);
    assert(brain_state() == BRAIN_SILENT);
    beat();
    assert(brain_state() == BRAIN_OK);

    /* Три перезапуска, потом отказ. */
    run(30000);
    for (int i = 0; i < 3; i++) {
        assert(brain_state() == BRAIN_RESTART && !brain_powered());
        run(5000);
        assert(brain_state() == BRAIN_BOOT && brain_powered());
        run(120000);
    }
    assert(brain_state() == BRAIN_FAILED && !brain_powered());
    beat();
    assert(brain_state() == BRAIN_FAILED);

    /* 10 минут работы обнуляют счётчик. */
    brain_init(now);
    run(120000);
    run(5000);
    for (int i = 0; i < 3010; i++) {
        beat();
        run(200);
    }
    run(30000);
    for (int i = 0; i < 3; i++) {
        assert(brain_state() == BRAIN_RESTART);
        run(125000);
    }

    /* H,0: не перезапускаем, через 20 с снимаем питание. */
    brain_init(now);
    beat();
    brain_heartbeat(seq++, 0, now);
    assert(brain_state() == BRAIN_SHUTDOWN && brain_powered());
    run(20000);
    assert(brain_state() == BRAIN_OFF && !brain_powered());
    run(200000);
    assert(brain_state() == BRAIN_OFF);
}

int main(void)
{
    test_proto();
    test_longest_telemetry();
    test_brain();
    puts("link: OK");
    return 0;
}
