#include "proto.h"

#include <stdio.h>
#include <string.h>

/* CRC-8/SMBUS: полином 0x07, начальное значение 0, без отражения. */
uint8_t proto_crc8(const char *data, size_t len)
{
    uint8_t crc = 0;

    while (len--) {
        crc ^= (uint8_t)*data++;
        for (int i = 0; i < 8; i++) {
            unsigned shifted = (unsigned)crc << 1;
            crc = (uint8_t)((crc & 0x80u) ? shifted ^ 0x07u : shifted);
        }
    }
    return crc;
}

static int hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Десятичное число со знаком; *s сдвигается за него. */
static bool number(const char **s, int min, int max, int *out)
{
    const char *p = *s;
    bool negative = *p == '-';
    int v = 0, digits = 0;

    if (negative) p++;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p++ - '0');
        if (++digits > 4) return false;
    }
    if (digits == 0) return false;
    if (negative) v = -v;
    if (v < min || v > max) return false;
    *out = v;
    *s = p;
    return true;
}

static bool field(const char **s, int min, int max, int *out)
{
    if (**s != ',') return false;
    (*s)++;
    return number(s, min, max, out);
}

/* body - строка между '$' и '*'. */
static bool parse(const char *body, msg_t *msg)
{
    msg_t m = {0};
    int seq;
    const char *s = body;

    if (!number(&s, 0, 255, &seq) || *s++ != ',') return false;
    m.seq = (uint8_t)seq;

    switch (*s++) {
    case 'M':
        m.type = MSG_MOTORS;
        if (!field(&s, -1000, 1000, &m.left) || !field(&s, -1000, 1000, &m.right)) {
            return false;
        }
        break;
    case 'S':
        m.type = MSG_STOP;
        break;
    case 'H':
        m.type = MSG_HEARTBEAT;
        if (!field(&s, 0, 1, &m.state)) return false;
        break;
    case 'B':
        m.type = MSG_SOUND;
        if (!field(&s, 1, 4, &m.sound)) return false;
        break;
    case 'W':
        m.type = MSG_TAIL;
        if (!field(&s, 0, 2, &m.tail)) return false;
        break;
    case 'R':
        m.type = MSG_TURN;
        if (!field(&s, 0, 255, &m.id) || !field(&s, -3600, 3600, &m.value)) {
            return false;
        }
        break;
    case 'D':
        m.type = MSG_MOVE;
        if (!field(&s, 0, 255, &m.id) || !field(&s, -9999, 9999, &m.value)
            || !field(&s, 0, 99, &m.speed)) {
            return false;
        }
        break;
    default:
        return false;
    }
    if (*s != '\0') return false;
    *msg = m;
    return true;
}

bool proto_feed(proto_parser_t *p, char c, msg_t *msg)
{
    if (c == '$') { /* начало кадра в любой момент */
        p->buf[0] = c;
        p->len = 1;
        return false;
    }
    if (p->len == 0 || c == '\r') {
        return false;
    }
    if (c != '\n') {
        if (p->len >= PROTO_MAX_FRAME - 1) {
            p->len = 0; /* слишком длинный */
        } else {
            p->buf[p->len++] = c;
        }
        return false;
    }

    size_t len = p->len;
    p->len = 0;
    /* $ body * H L */
    if (len < 5 || p->buf[len - 3] != '*') return false;
    int hi = hex(p->buf[len - 2]), lo = hex(p->buf[len - 1]);
    if (hi < 0 || lo < 0) return false;
    if (proto_crc8(&p->buf[1], len - 4) != (uint8_t)(hi * 16 + lo)) return false;
    p->buf[len - 3] = '\0';
    return parse(&p->buf[1], msg);
}

size_t proto_frame(char *out, size_t size, const char *body)
{
    int n = snprintf(out, size, "$%s*%02X\n", body,
                     (unsigned)proto_crc8(body, strlen(body)));

    return n > 0 && (size_t)n < size && n <= PROTO_MAX_FRAME ? (size_t)n : 0;
}
