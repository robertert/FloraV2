/*
 * Sprawdzenie flora_spool na komputerze, na flashu symulowanym w RAM.
 *
 * Symulacja zachowuje sie jak NOR: zapis tylko zeruje bity, kasowanie
 * sektora ustawia 0xFF. "Restart" = nowa struktura flora_spool_t na tym
 * samym flashu. "Zanik zasilania" = zapis uciety po zadanej liczbie bajtow.
 *
 *   cc -O2 -Wall -I../include -o test test.c ../flora_spool.c
 *   ./test            # kod wyjscia 0 = OK
 */
#include <stdio.h>
#include <string.h>

#include "flora_spool.h"

#define NSEC 4
static uint8_t s_flash[NSEC * FLORA_SPOOL_SECTOR];
static long    s_cut = -1;   /* >= 0: tyle bajtow zapisu przejdzie, potem "zanik" */

static int f_read(void *ctx, uint32_t off, void *buf, size_t n)
{
    (void)ctx;
    if (off + n > sizeof s_flash) return -1;
    memcpy(buf, s_flash + off, n);
    return 0;
}

static int f_write(void *ctx, uint32_t off, const void *buf, size_t n)
{
    (void)ctx;
    if (off + n > sizeof s_flash) return -1;
    const uint8_t *b = buf;
    for (size_t i = 0; i < n; i++) {
        if (s_cut == 0) return -1;
        if (s_cut > 0) s_cut--;
        s_flash[off + i] &= b[i];
    }
    return 0;
}

static int f_erase(void *ctx, uint32_t off)
{
    (void)ctx;
    if (off % FLORA_SPOOL_SECTOR || off >= sizeof s_flash) return -1;
    memset(s_flash + off, 0xFF, FLORA_SPOOL_SECTOR);
    return 0;
}

static const flora_spool_flash_t FL = {
    .read = f_read, .write = f_write, .erase = f_erase, .size = sizeof s_flash,
};

static int s_fail;

static void check(int ok, const char *what)
{
    printf("%s  %s\n", ok ? "OK  " : "FAIL", what);
    if (!ok) s_fail++;
}

static flora_spool_t s_sp, s_sp2;
static flora_spool_rec_t s_rec;

static void wipe(void)
{
    memset(s_flash, 0xA5, sizeof s_flash);   /* obcy obszar, nie 0xFF */
    s_cut = -1;
}

static int put(flora_spool_t *s, int i, size_t pad)
{
    char d[FLORA_SPOOL_DATA_MAX];
    int n = snprintf(d, sizeof d, "{\"i\":%d}", i);
    while ((size_t)n < pad && (size_t)n < sizeof d) d[n++] = ' ';
    return flora_spool_append(s, "tele/power", d, (size_t)n, 1000000ull + (uint64_t)i, 0);
}

/** Wartosc "i" z rekordu. */
static int rec_i(const flora_spool_rec_t *r)
{
    int i = -1;
    sscanf((const char *)r->data, "{\"i\":%d}", &i);
    return i;
}

static void test_basic(void)
{
    wipe();
    check(flora_spool_init(&s_sp, &FL, 7) == 0, "start na obcym obszarze formatuje");
    check(flora_spool_pending(&s_sp) == 0, "pusty bufor");
    for (int i = 0; i < 3; i++) put(&s_sp, i, 0);
    check(flora_spool_pending(&s_sp) == 3, "3 rekordy do wyslania");

    flora_spool_pos_t c = flora_spool_begin(&s_sp);
    int got[3] = { -1, -1, -1 }, n = 0;
    while (n < 3 && flora_spool_next(&s_sp, &c, &s_rec)) {
        got[n++] = rec_i(&s_rec);
        check(strcmp(s_rec.topic, "tele/power") == 0, "temat zachowany");
    }
    check(n == 3 && got[0] == 0 && got[1] == 1 && got[2] == 2, "kolejnosc zapisu");
    check(!flora_spool_next(&s_sp, &c, &s_rec), "potem koniec");

    /* Oznaczenie dwoch pierwszych i restart. */
    c = flora_spool_begin(&s_sp);
    for (int i = 0; i < 2; i++) {
        flora_spool_next(&s_sp, &c, &s_rec);
        check(flora_spool_mark_sent(&s_sp, &s_rec) == 0, "oznaczenie wyslanego");
    }
    check(flora_spool_mark_sent(&s_sp, &s_rec) == 1, "drugie oznaczenie nic nie robi");
    check(flora_spool_pending(&s_sp) == 1, "zostal 1");

    check(flora_spool_init(&s_sp2, &FL, 8) == 0, "restart");
    check(flora_spool_pending(&s_sp2) == 1, "po restarcie dalej 1 do wyslania");
    c = flora_spool_begin(&s_sp2);
    check(flora_spool_next(&s_sp2, &c, &s_rec) && rec_i(&s_rec) == 2, "po restarcie trzeci rekord");
    put(&s_sp2, 3, 0);
    check(s_rec.seq < s_sp2.seq, "numeracja rosnie po restarcie");
    check(flora_spool_pending(&s_sp2) == 2, "dopisanie po restarcie");
}

static void test_wrap(void)
{
    wipe();
    flora_spool_init(&s_sp, &FL, 1);
    /* Rekord ok. 300 B: ok. 13 na sektor, 4 sektory -> zawijanie po ~50. */
    const int N = 200;
    for (int i = 0; i < N; i++) {
        if (put(&s_sp, i, 260) != 0) {
            check(0, "zapis przy zawijaniu");
            return;
        }
    }
    check(s_sp.st.dropped > 0, "pelny bufor gubi najstarsze");
    check(flora_spool_pending(&s_sp) + s_sp.st.dropped == (uint32_t)N, "pending + dropped = zapisane");

    flora_spool_pos_t c = flora_spool_begin(&s_sp);
    int prev = -1, cnt = 0, ok = 1;
    while (flora_spool_next(&s_sp, &c, &s_rec)) {
        int i = rec_i(&s_rec);
        if (i != prev + 1 && prev >= 0) ok = 0;
        prev = i;
        cnt++;
    }
    check(ok && prev == N - 1, "ciagle, najnowsze zachowane");
    check((uint32_t)cnt == flora_spool_pending(&s_sp), "odczyt = pending");

    flora_spool_init(&s_sp2, &FL, 2);
    check(flora_spool_pending(&s_sp2) == flora_spool_pending(&s_sp), "restart: to samo pending");
    c = flora_spool_begin(&s_sp2);
    flora_spool_next(&s_sp2, &c, &s_rec);
    check(rec_i(&s_rec) == N - cnt, "restart: ten sam najstarszy");

    /* Wyslanie wszystkiego i dalsze zapisy. */
    c = flora_spool_begin(&s_sp2);
    while (flora_spool_next(&s_sp2, &c, &s_rec)) flora_spool_mark_sent(&s_sp2, &s_rec);
    check(flora_spool_pending(&s_sp2) == 0, "wszystko wyslane");
    for (int i = 0; i < 30; i++) put(&s_sp2, 1000 + i, 260);   /* mniej niz pojemnosc */
    check(s_sp2.st.dropped == 0, "wyslane kasowane bez liczenia jako zgubione");
    check(flora_spool_pending(&s_sp2) == 30, "30 nowych");
}

static void test_torn(void)
{
    wipe();
    flora_spool_init(&s_sp, &FL, 1);
    for (int i = 0; i < 3; i++) put(&s_sp, i, 0);
    s_cut = 20;                         /* zanik w polowie naglowka */
    check(put(&s_sp, 3, 0) != 0, "przerwany zapis zglasza blad");
    s_cut = -1;

    flora_spool_init(&s_sp2, &FL, 2);
    check(s_sp2.st.bad == 1, "skan wykrywa przerwany zapis");
    check(flora_spool_pending(&s_sp2) == 3, "wczesniejsze rekordy cale");
    check(put(&s_sp2, 4, 0) == 0, "zapis po przerwanym idzie dalej");
    flora_spool_pos_t c = flora_spool_begin(&s_sp2);
    int last = -1, n = 0;
    while (flora_spool_next(&s_sp2, &c, &s_rec)) { last = rec_i(&s_rec); n++; }
    check(n == 4 && last == 4, "nowy rekord czytelny za przerwanym");

    /* Zly bajt w tresci = zle CRC. */
    wipe();
    flora_spool_init(&s_sp, &FL, 1);
    put(&s_sp, 1, 0);
    put(&s_sp, 2, 0);
    s_flash[8 + 32 + 12] &= 0x0F;        /* tresc pierwszego rekordu */
    flora_spool_init(&s_sp2, &FL, 2);
    check(s_sp2.st.bad == 1 && flora_spool_pending(&s_sp2) == 0, "zle CRC zatrzymuje sektor");
}

static void test_mark_after_wrap(void)
{
    wipe();
    flora_spool_init(&s_sp, &FL, 1);
    put(&s_sp, 0, 260);
    flora_spool_pos_t c = flora_spool_begin(&s_sp);
    flora_spool_next(&s_sp, &c, &s_rec);
    for (int i = 1; i < 120; i++) put(&s_sp, i, 260);   /* sektor rekordu 0 skasowany */
    uint32_t p = flora_spool_pending(&s_sp);
    check(flora_spool_mark_sent(&s_sp, &s_rec) == 1, "rekordu po zawinieciu juz nie ma");
    check(flora_spool_pending(&s_sp) == p, "pending bez zmian");
}

static void test_limits(void)
{
    wipe();
    flora_spool_init(&s_sp, &FL, 1);
    char big[FLORA_SPOOL_DATA_MAX + 2];
    memset(big, 'x', sizeof big);
    check(flora_spool_append(&s_sp, "tele/x", big, sizeof big, 0, 0) == -1, "za dluga tresc");
    check(flora_spool_append(&s_sp, "", "{}", 2, 0, 0) == -1, "pusty temat");
    check(flora_spool_append(&s_sp, "tele/x", big, FLORA_SPOOL_DATA_MAX, 0, 0) == 0, "tresc maks.");
    flora_spool_t bad;
    flora_spool_flash_t one = FL;
    one.size = FLORA_SPOOL_SECTOR;
    check(flora_spool_init(&bad, &one, 1) == -1, "jeden sektor odrzucony");
    check(flora_spool_init(&bad, &FL, 0) == -1, "boot 0 odrzucony");
}

static void test_time(void)
{
    flora_spool_rec_t r = { .boot = 5, .uptime_ms = 10000, .ts_ms = 0 };
    uint64_t t = 0;
    check(!flora_spool_resolve_ts(&r, 5, 20000, 0, &t), "bez zegara: brak czasu");
    check(flora_spool_resolve_ts(&r, 5, 20000, 1700000020000ull, &t) && t == 1700000010000ull,
          "ten sam rozruch: czas wstecz od teraz");
    check(!flora_spool_resolve_ts(&r, 6, 20000, 1700000020000ull, &t), "inny rozruch: brak czasu");
    r.ts_ms = 1600000000000ull;
    check(flora_spool_resolve_ts(&r, 6, 0, 0, &t) && t == 1600000000000ull, "czas z rekordu");
}

static void test_policy(void)
{
    static const char *const T[] = { "tele/power", "head/sun" };
    flora_spool_policy_t p;
    flora_spool_policy_init(&p, T, 2, 60000);
    check(flora_spool_policy_take(&p, "tele/power", 1000), "pierwszy od razu");
    check(!flora_spool_policy_take(&p, "tele/power", 30000), "za wczesnie");
    check(flora_spool_policy_take(&p, "head/sun", 30000), "inny temat osobno");
    check(flora_spool_policy_take(&p, "tele/power", 61000), "po odstepie");
    check(!flora_spool_policy_take(&p, "tele/pose_odom", 1000), "spoza listy");
    check(!flora_spool_policy_take(&p, "buf/tele/power", 1000), "temat bufora nie wraca");
    flora_spool_policy_reset(&p);
    check(flora_spool_policy_take(&p, "tele/power", 62000), "po resecie od razu");
}

int main(void)
{
    test_basic();
    test_wrap();
    test_torn();
    test_mark_after_wrap();
    test_limits();
    test_time();
    test_policy();
    printf("WYNIK: %s\n", s_fail ? "BLEDY" : "OK");
    return s_fail ? 1 : 0;
}
