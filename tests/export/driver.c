#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#if !defined(_WIN32)
#include <pthread.h>
#endif
#include "mathlib.h"

static void *adds(void *c) {
    for (int i = 0; i < 1000; i++) eider_counter_add(c, "thread", 5, i % 2 ? 2 : -1);
    return NULL;
}

/* text, bytes and state (#349) */
static void values(void) {
    char in[] = "h\xc3\xa9llo";
    eider_string s = eider_echo(in, strlen(in));
    in[0] = 'x'; /* the library has its own copy */
    printf("%s %d\n", s.ptr, (int)s.len);
    eider_free(s.ptr);
    s = eider_shout("ab", 2, 3);
    printf("%s %d\n", s.ptr, (int)s.len);
    eider_free(s.ptr);
    s = eider_echo(NULL, 0);
    printf("[%s] %d\n", s.ptr, (int)s.len);
    eider_free(s.ptr);
    const uint8_t raw[4] = { 0, 255, 0, 7 };
    eider_bytes b = eider_reversed(raw, 4, 1);
    printf("%d %d %d %d\n", b.ptr[0], b.ptr[1], b.ptr[2], (int)b.len);
    eider_free(b.ptr);
    b = eider_reversed(NULL, 0, 0);
    printf("%d %d\n", (int)b.len, (int)eider_count(raw, 4));
    eider_free(b.ptr);

    size_t n = 3 << 20;
    uint8_t *big = malloc(n);
    memset(big, 9, n);
    b = eider_reversed(big, n, 0);
    printf("%d\n", b.len == n && b.ptr != big && !memcmp(b.ptr, big, n));
    free(big);
    eider_free(b.ptr);

    eider_Counter *c = eider_counter_new();
    eider_counter_add(c, "first", 5, 40);
    eider_counter_add(c, "second", 6, 2);
    s = eider_counter_last(c);
    printf("%lld %s\n", (long long)eider_counter_total(c), s.ptr);
    eider_free(s.ptr);
    eider_Counter *d = eider_counter_share(c);
    eider_Counter_release(c);
#if !defined(_WIN32)
    pthread_t t[4];
    for (int i = 0; i < 4; i++) pthread_create(&t[i], NULL, adds, d);
    for (int i = 0; i < 4; i++) pthread_join(t[i], NULL);
#else
    for (int i = 0; i < 4; i++) adds(d);
#endif
    printf("%lld\n", (long long)eider_counter_total(d));
    eider_Counter_release(d);
    eider_Counter_release(NULL);
}

int main(void) {
    printf("%d\n", eider_add(40, 2));
    R_Vec2 a = { 1, 2 }, b = { 3, 4 };
    printf("%lld\n", (long long)eider_dot(a, b));
    printf("%d\n", eider_is_even(10) ? 1 : 0);
    printf("%s\n", eider_greeting());
    printf("%d\n", eider_checked_div(7, 2));
    values();
    return 0;
}
