/*
 * lexer.c - tokenizer for the RPN language.
 *
 * Tokens are separated by white space and are lower-cased, which makes the
 * language case-insensitive.  '#' starts a comment that runs to the end of
 * the line and also ends a token (so "3#x" is the token "3"). Braces
 * and, in builds with arrays, brackets are tokens of their own.
 */
#include <ctype.h>
#include "intern.h"

static int delimiter(char ch)
{
#if RPN_HAS_ARRAYS
    if (ch == '[' || ch == ']') {
        return 1;
    }
#endif
    return ch == '{' || ch == '}';
}

int rpn_next_token(const char **pp, char *buf, size_t bufsz)
{
    const char *p = *pp;
    size_t n = 0;
    int too_long = 0;

    if (bufsz == 0) {
        return -1;
    }

    for (;;) {
        while (*p != '\0' && isspace((unsigned char)*p)) {
            p++;
        }
        if (*p == '#') {
            while (*p != '\0' && *p != '\n') {
                p++;
            }
            continue;
        }
        break;
    }
    if (*p == '\0') {
        *pp = p;
        buf[0] = '\0';
        return 0;
    }
    if (delimiter(*p)) {
        *pp = p + 1;
        if (bufsz < 2) {
            buf[0] = '\0';
            return -1;
        }
        buf[0] = *p;
        buf[1] = '\0';
        *pp = p + 1;
        return 1;
    }
    while (*p != '\0' && *p != '#' && !delimiter(*p) &&
           !isspace((unsigned char)*p)) {
        if (n + 1 < bufsz) {
            buf[n++] = (char)tolower((unsigned char)*p);
        } else {
            too_long = 1;
        }
        p++;
    }
    buf[n] = '\0';
    *pp = p;
    return too_long ? -1 : 1;
}
