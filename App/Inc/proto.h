#ifndef PROTO_H
#define PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Кадры UART Blue Pill <-> Orange Pi, см. Docs/Protocol.md. Без HAL. */
#define PROTO_MAX_FRAME 96 /* вместе с '$' и '\n' */
/* Менять вместе с OrangePi/proto.py при несовместимом изменении кадров. */
#define PROTO_VERSION   2

typedef enum { MSG_MOTORS, MSG_STOP, MSG_HEARTBEAT, MSG_SOUND, MSG_TAIL,
               MSG_TURN, MSG_MOVE } msg_type_t;

typedef struct {
    msg_type_t type;
    uint8_t seq;
    int left, right; /* MSG_MOTORS: -1000..1000 */
    int state;       /* MSG_HEARTBEAT: 1 - работаю, 0 - выключаюсь */
    int sound;       /* MSG_SOUND: 1..4, как команды терминала */
    int tail;        /* MSG_TAIL: 0..2, см. tail.h */
    int id;          /* MSG_TURN, MSG_MOVE: номер цели 0..255 */
    int value;       /* градусы (-3600..3600) или см (-9999..9999) */
    int speed;       /* MSG_MOVE: см/с, 0 - по умолчанию */
} msg_t;

typedef struct {
    char buf[PROTO_MAX_FRAME];
    size_t len; /* 0 - ждём '$' */
} proto_parser_t;

uint8_t proto_crc8(const char *data, size_t len);

/* Принять байт. true - получен верный кадр, он записан в msg. */
bool proto_feed(proto_parser_t *p, char c, msg_t *msg);

/* Обернуть body в "$body*CRC\n". Возвращает длину или 0, если не помещается. */
size_t proto_frame(char *out, size_t size, const char *body);

#endif
