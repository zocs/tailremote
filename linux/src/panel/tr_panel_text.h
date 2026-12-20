#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

typedef enum {
    TR_PANEL_PASTE_OK,
    TR_PANEL_PASTE_INVALID,
    TR_PANEL_PASTE_TOO_LONG,
    TR_PANEL_PASTE_EMPTY,
} tr_panel_paste_result_t;

static inline bool tr_panel_paste_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

/* Paste atomically: invalid or oversized clipboard text never changes the field. */
static inline tr_panel_paste_result_t tr_panel_append_paste(char *buffer, size_t capacity,
                                                            const char *text, size_t length,
                                                            bool token) {
    if (!buffer || !capacity || !text) return TR_PANEL_PASTE_INVALID;
    while (length && tr_panel_paste_space((unsigned char)*text)) { ++text; --length; }
    while (length && tr_panel_paste_space((unsigned char)text[length - 1])) --length;
    if (!length) return TR_PANEL_PASTE_EMPTY;
    size_t current = strnlen(buffer, capacity);
    if (current == capacity || length >= capacity - current) return TR_PANEL_PASTE_TOO_LONG;
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)text[i];
        bool valid = c >= 0x21 && c < 0x7f;
        if (token) valid = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                           (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!valid) return TR_PANEL_PASTE_INVALID;
    }
    memcpy(buffer + current, text, length);
    buffer[current + length] = '\0';
    return TR_PANEL_PASTE_OK;
}
