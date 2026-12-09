/**
 * @file flora_spool.c
 * @brief Bufor telemetrii we flashu, opis w flora_spool.h.
 */
#include <string.h>

#include "flora_spool.h"

#define SEC          FLORA_SPOOL_SECTOR
#define SEC_MAGIC    0x4C505346u   /* "FSPL" */
#define SEC_HDR      8u            /* magic u32 + numer sektora u32 */
#define REC_MAGIC    0x5352u       /* "RS" */
#define REC_ERASED   0xFFFFu

/** Naglowek rekordu, 32 B. Obie platformy (ESP32-S3, host) sa little endian. */
typedef struct __attribute__((packed)) {
    uint16_t magic;      /* zapisywany na koncu */
    uint8_t  sent;       /* 0xFF = do wyslania, 0x00 = wyslany; poza CRC */
    uint8_t  tlen;
    uint16_t dlen;
    uint16_t rsv;
    uint32_t seq;
    uint32_t boot;
    uint32_t uptime_ms;
    uint64_t ts_ms;
    uint32_t crc;
} rec_hdr_t;

_Static_assert(sizeof(rec_hdr_t) == 32, "rec_hdr_t: 32 B");

#define REC_HDR ((uint32_t)sizeof(rec_hdr_t))

static uint32_t rec_size(uint32_t tlen, uint32_t dlen)
{
    return (REC_HDR + tlen + dlen + 3u) & ~3u;
}

static uint32_t crc32_upd(uint32_t c, const void *buf, size_t n)
{
    const uint8_t *p = buf;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) {
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
        }
    }
    return c;
}

static uint32_t rec_crc(const rec_hdr_t *h, const void *topic, const void *data)
{
    rec_hdr_t c = *h;
    c.magic = REC_ERASED;
    c.sent  = 0xFF;
    c.crc   = 0;
    uint32_t v = crc32_upd(0xFFFFFFFFu, &c, sizeof c);
    v = crc32_upd(v, topic, h->tlen);
    v = crc32_upd(v, data, h->dlen);
    return ~v;
}

/* ---------------- dostep do flasha ---------------- */

static int rd(flora_spool_t *s, uint32_t sector, uint32_t off, void *buf, size_t n)
{
    if (s->fl.read(s->fl.ctx, sector * SEC + off, buf, n) != 0) {
        s->st.errors++;
        return -2;
    }
    return 0;
}

static int wr(flora_spool_t *s, uint32_t sector, uint32_t off, const void *buf, size_t n)
{
    if (s->fl.write(s->fl.ctx, sector * SEC + off, buf, n) != 0) {
        s->st.errors++;
        return -2;
    }
    return 0;
}

/** Naglowek sektora; false = sektor pusty albo obcy. */
static bool sec_hdr(flora_spool_t *s, uint32_t sector, uint32_t *seq)
{
    uint32_t h[2];
    if (rd(s, sector, 0, h, sizeof h) != 0 || h[0] != SEC_MAGIC) {
        return false;
    }
    *seq = h[1];
    return true;
}

/** Kasuje sektor i zaklada naglowek: najpierw numer, magic na koncu. */
static int sec_start(flora_spool_t *s, uint32_t sector, uint32_t seq)
{
    if (s->fl.erase(s->fl.ctx, sector * SEC) != 0) {
        s->st.errors++;
        return -2;
    }
    const uint32_t magic = SEC_MAGIC;
    if (wr(s, sector, 4, &seq, 4) != 0 || wr(s, sector, 0, &magic, 4) != 0) {
        return -2;
    }
    return 0;
}

/**
 * Sprawdza naglowek rekordu pod off.
 * @return 1 rekord (format ok, CRC nie sprawdzone), 0 koniec danych (pusto),
 *         -1 przerwany zapis albo smieci
 */
static int hdr_check(const rec_hdr_t *h, uint32_t off)
{
    if (h->magic == REC_ERASED) {
        const uint8_t *b = (const uint8_t *)h;
        for (size_t i = 0; i < sizeof *h; i++) {
            if (b[i] != 0xFF) {
                return -1;
            }
        }
        return 0;
    }
    if (h->magic != REC_MAGIC || h->tlen == 0 || h->tlen > FLORA_SPOOL_TOPIC_MAX ||
        h->dlen > FLORA_SPOOL_DATA_MAX || off + rec_size(h->tlen, h->dlen) > SEC) {
        return -1;
    }
    return 1;
}

/**
 * Przechodzi rekordy sektora wczytanego do s->buf.
 * @param end     offset za ostatnim poprawnym rekordem
 * @param torn    true, gdy dalej sa smieci (przerwany zapis)
 * @param pending niewyslane rekordy
 * @param first   offset pierwszego niewyslanego (SEC gdy brak)
 * @param maxseq  najwiekszy numer rekordu (bez zmiany, gdy brak rekordow)
 */
static void walk_buf(const flora_spool_t *s, uint32_t *end, bool *torn, uint32_t *pending,
                     uint32_t *first, uint32_t *maxseq)
{
    uint32_t off = SEC_HDR;
    *torn = false;
    *pending = 0;
    *first = SEC;
    while (off + REC_HDR <= SEC) {
        rec_hdr_t h;
        memcpy(&h, s->buf + off, sizeof h);
        int r = hdr_check(&h, off);
        if (r == 0) {
            break;
        }
        if (r < 0 || rec_crc(&h, s->buf + off + REC_HDR, s->buf + off + REC_HDR + h.tlen) != h.crc) {
            *torn = true;
            break;
        }
        if (h.sent == 0xFF) {
            if (*pending == 0) {
                *first = off;
            }
            (*pending)++;
        }
        if (h.seq > *maxseq) {
            *maxseq = h.seq;
        }
        off += rec_size(h.tlen, h.dlen);
    }
    *end = off;
}

/* ---------------- start ---------------- */

int flora_spool_init(flora_spool_t *s, const flora_spool_flash_t *fl, uint32_t boot)
{
    if (!s || !fl || !fl->read || !fl->write || !fl->erase || fl->size % SEC != 0 ||
        fl->size / SEC < 2 || boot == 0) {
        return -1;
    }
    memset(s, 0, sizeof *s);
    s->fl   = *fl;
    s->nsec = fl->size / SEC;
    s->boot = boot;

    /* Najnowszy sektor = najwiekszy numer. */
    bool any = false;
    uint32_t best = 0;
    for (uint32_t i = 0; i < s->nsec; i++) {
        uint32_t q;
        if (sec_hdr(s, i, &q) && (!any || q > best)) {
            any = true;
            best = q;
            s->head = i;
        }
    }
    if (s->st.errors) {
        return -2;
    }
    if (!any) {
        /* Pusty albo obcy obszar: zaczynamy od sektora 0. */
        if (sec_start(s, 0, 1) != 0) {
            return -2;
        }
        s->head = s->start = 0;
        s->head_seq = 1;
        s->count = 1;
        s->woff = SEC_HDR;
        s->tail = (flora_spool_pos_t){ 0, SEC_HDR };
        s->seq = 1;
        s->ready = true;
        return 0;
    }
    s->head_seq = best;

    /* Lancuch wstecz: sektory o kolejnych numerach. Reszta to stare
     * resztki (np. przerwane formatowanie) - nadpisze je zawijanie. */
    s->start = s->head;
    s->count = 1;
    uint32_t q_start = best;
    while (s->count < s->nsec) {
        uint32_t p = (s->start + s->nsec - 1) % s->nsec, q;
        if (!sec_hdr(s, p, &q) || q != q_start - 1) {
            break;
        }
        s->start = p;
        q_start = q;
        s->count++;
    }

    /* Rekordy od najstarszego sektora. */
    bool tail_set = false;
    uint32_t maxseq = 0;
    for (uint32_t k = 0; k < s->count; k++) {
        uint32_t sec = (s->start + k) % s->nsec;
        if (rd(s, sec, 0, s->buf, SEC) != 0) {
            return -2;
        }
        uint32_t end, pend, first;
        bool torn;
        walk_buf(s, &end, &torn, &pend, &first, &maxseq);
        if (torn) {
            s->st.bad++;
        }
        s->pending += pend;
        if (!tail_set && pend) {
            s->tail = (flora_spool_pos_t){ sec, first };
            tail_set = true;
        }
        if (sec == s->head) {
            /* Za przerwanym zapisem nie piszemy - flash tam nie jest skasowany. */
            s->woff = torn ? SEC : end;
        }
    }
    if (!tail_set) {
        s->tail = (flora_spool_pos_t){ s->head, s->woff };
    }
    s->seq = maxseq + 1;
    s->ready = true;
    return 0;
}

/* ---------------- zapis ---------------- */

/** Nowy sektor do zapisu; przy pelnym buforze kasuje najstarszy. */
static int advance(flora_spool_t *s)
{
    uint32_t next = (s->head + 1) % s->nsec;
    if (s->count == s->nsec) {
        /* next to najstarszy sektor lancucha: jego niewyslane przepadaja. */
        if (rd(s, next, 0, s->buf, SEC) == 0) {
            uint32_t end, pend, first, mx = 0;
            bool torn;
            walk_buf(s, &end, &torn, &pend, &first, &mx);
            s->pending -= pend <= s->pending ? pend : s->pending;
            s->st.dropped += pend;
        }
        s->start = (s->start + 1) % s->nsec;
        s->count--;
        if (s->tail.sector == next) {
            s->tail = (flora_spool_pos_t){ s->start, SEC_HDR };
        }
    }
    if (sec_start(s, next, s->head_seq + 1) != 0) {
        return -2;
    }
    s->head = next;
    s->head_seq++;
    s->count++;
    s->woff = SEC_HDR;
    return 0;
}

int flora_spool_append(flora_spool_t *s, const char *topic, const void *data, size_t len,
                       uint64_t ts_ms, uint32_t uptime_ms)
{
    if (!s || !s->ready || !topic || (!data && len)) {
        return -1;
    }
    size_t tlen = strlen(topic);
    if (tlen == 0 || tlen > FLORA_SPOOL_TOPIC_MAX || len > FLORA_SPOOL_DATA_MAX) {
        return -1;
    }
    uint32_t size = rec_size((uint32_t)tlen, (uint32_t)len);
    if (s->woff + size > SEC) {
        int r = advance(s);
        if (r != 0) {
            return r;
        }
    }

    rec_hdr_t h = {
        .magic = REC_MAGIC, .sent = 0xFF, .tlen = (uint8_t)tlen, .dlen = (uint16_t)len,
        .rsv = 0xFFFF, .seq = s->seq, .boot = s->boot, .uptime_ms = uptime_ms, .ts_ms = ts_ms,
    };
    h.crc = rec_crc(&h, topic, data);

    memset(s->buf, 0xFF, size);
    memcpy(s->buf, &h, sizeof h);
    memcpy(s->buf + REC_HDR, topic, tlen);
    if (len) {
        memcpy(s->buf + REC_HDR + tlen, data, len);
    }
    /* Wszystko poza magic, potem magic: obecny magic = rekord caly. */
    if (wr(s, s->head, s->woff + 2, s->buf + 2, size - 2) != 0 ||
        wr(s, s->head, s->woff, s->buf, 2) != 0) {
        s->woff = SEC;   /* nie pisac po niepewnym miejscu */
        return -2;
    }
    s->woff += size;
    s->seq++;
    s->pending++;
    s->st.stored++;
    return 0;
}

/* ---------------- odczyt i wysylka ---------------- */

flora_spool_pos_t flora_spool_begin(const flora_spool_t *s)
{
    return s->tail;
}

static bool pos_eq(flora_spool_pos_t a, flora_spool_pos_t b)
{
    return a.sector == b.sector && a.off == b.off;
}

bool flora_spool_next(flora_spool_t *s, flora_spool_pos_t *cur, flora_spool_rec_t *out)
{
    if (!s || !s->ready || !cur || !out) {
        return false;
    }
    for (;;) {
        bool at_tail = pos_eq(*cur, s->tail);
        if (cur->sector == s->head && cur->off >= s->woff) {
            return false;
        }
        bool sector_end = cur->off + REC_HDR > SEC;
        rec_hdr_t h;
        if (!sector_end) {
            if (rd(s, cur->sector, cur->off, &h, sizeof h) != 0) {
                return false;
            }
            sector_end = hdr_check(&h, cur->off) != 1;
        }
        if (!sector_end) {
            if (rd(s, cur->sector, cur->off + REC_HDR, out->topic, h.tlen) != 0 ||
                (h.dlen && rd(s, cur->sector, cur->off + REC_HDR + h.tlen, out->data, h.dlen) != 0)) {
                return false;
            }
            sector_end = rec_crc(&h, out->topic, out->data) != h.crc;
        }
        if (sector_end) {
            if (cur->sector == s->head) {
                return false;
            }
            cur->sector = (cur->sector + 1) % s->nsec;
            cur->off = SEC_HDR;
            if (at_tail) {
                s->tail = *cur;
            }
            continue;
        }

        flora_spool_pos_t pos = *cur;
        cur->off += rec_size(h.tlen, h.dlen);
        if (h.sent != 0xFF) {
            if (at_tail) {
                s->tail = *cur;   /* wyslane z przodu - nie czytac ich znowu */
            }
            continue;
        }
        out->pos = pos;
        out->next = *cur;
        out->seq = h.seq;
        out->boot = h.boot;
        out->uptime_ms = h.uptime_ms;
        out->ts_ms = h.ts_ms;
        out->topic[h.tlen] = 0;
        out->len = h.dlen;
        out->data[h.dlen] = 0;
        return true;
    }
}

int flora_spool_mark_sent(flora_spool_t *s, const flora_spool_rec_t *rec)
{
    if (!s || !s->ready || !rec) {
        return 1;
    }
    rec_hdr_t h;
    if (rec->pos.sector >= s->nsec || rec->pos.off + REC_HDR > SEC ||
        rd(s, rec->pos.sector, rec->pos.off, &h, sizeof h) != 0 ||
        h.magic != REC_MAGIC || h.seq != rec->seq || h.sent != 0xFF) {
        return 1;
    }
    const uint8_t zero = 0;
    if (wr(s, rec->pos.sector, rec->pos.off + 2, &zero, 1) != 0) {
        return -2;
    }
    if (s->pending) {
        s->pending--;
    }
    s->st.sent++;
    if (pos_eq(s->tail, rec->pos)) {
        s->tail = rec->next;
    }
    return 0;
}

uint32_t flora_spool_pending(const flora_spool_t *s)
{
    return s ? s->pending : 0;
}

bool flora_spool_resolve_ts(const flora_spool_rec_t *rec, uint32_t boot_now,
                            uint32_t uptime_now, uint64_t now_ms, uint64_t *out)
{
    if (rec->ts_ms) {
        *out = rec->ts_ms;
        return true;
    }
    if (rec->boot != boot_now || now_ms == 0 || uptime_now < rec->uptime_ms) {
        return false;
    }
    uint64_t back = (uint64_t)(uptime_now - rec->uptime_ms);
    if (back > now_ms) {
        return false;
    }
    *out = now_ms - back;
    return true;
}

/* ---------------- polityka ---------------- */

void flora_spool_policy_init(flora_spool_policy_t *p, const char *const *topics, uint8_t n,
                             uint32_t gap_ms)
{
    memset(p, 0, sizeof *p);
    p->topics = topics;
    p->n = n > FLORA_SPOOL_POLICY_MAX ? FLORA_SPOOL_POLICY_MAX : n;
    p->gap_ms = gap_ms;
}

bool flora_spool_policy_take(flora_spool_policy_t *p, const char *topic, uint32_t now_ms)
{
    for (uint8_t i = 0; i < p->n; i++) {
        if (strcmp(p->topics[i], topic) != 0) {
            continue;
        }
        if (p->have[i] && now_ms - p->last_ms[i] < p->gap_ms) {
            return false;
        }
        p->have[i] = true;
        p->last_ms[i] = now_ms;
        return true;
    }
    return false;
}

void flora_spool_policy_reset(flora_spool_policy_t *p)
{
    memset(p->have, 0, sizeof p->have);
}
