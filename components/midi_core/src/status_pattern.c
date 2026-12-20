#include "status_pattern.h"

const char *status_name(status_t s)
{
    switch (s) {
    case STATUS_IDLE: return "off";
    case STATUS_SCANNING: return "scanning";
    case STATUS_CONNECTING: return "connecting";
    case STATUS_READY: return "ready";
    case STATUS_ERROR: return "error";
    }
    return "?";
}

status_t status_shown(status_t current, bool error_active)
{
    return error_active ? STATUS_ERROR : current;
}

status_pattern_t status_pattern(status_t s)
{
    switch (s) {
    case STATUS_SCANNING: return (status_pattern_t){.b = 255, .period_ms = 500, .blink = true};
    case STATUS_CONNECTING: return (status_pattern_t){.b = 255, .period_ms = 120, .blink = true};
    case STATUS_READY: return (status_pattern_t){.g = 255, .period_ms = 200};
    case STATUS_ERROR: return (status_pattern_t){.r = 255, .period_ms = 200};
    case STATUS_IDLE:
    default: return (status_pattern_t){.period_ms = 200};
    }
}

void status_colour(status_t s, bool lit, uint8_t *r, uint8_t *g, uint8_t *b)
{
    status_pattern_t p = status_pattern(s);
    bool on = p.blink ? lit : true;
    *r = on ? p.r : 0;
    *g = on ? p.g : 0;
    *b = on ? p.b : 0;
}
