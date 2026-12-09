/**
 * @file flora_spool.h
 * @brief Bufor telemetrii na czas braku polaczenia: dziennik rekordow we flashu.
 *
 * Czysty C bez ESP-IDF: operacje flasha (odczyt, zapis, kasowanie sektora)
 * podaje wywolujacy, wiec na hoscie ten sam kod dziala na flashu
 * symulowanym w RAM (host/test.c).
 *
 * UKLAD. Obszar dzielony na sektory po 4 kB, uzywane po kolei w kolko.
 * Sektor zaczyna sie naglowkiem (magic + numer sektora rosnacy przy kazdym
 * nowym sektorze), dalej rekordy wyrownane do 4 B:
 *
 *     [naglowek 32 B][temat][tresc]
 *
 * Gdy miejsca brak, kasowany jest najstarszy sektor: gubimy najstarsze dane,
 * nie najnowsze (licznik dropped).
 *
 * ODPORNOSC NA ZANIK ZASILANIA.
 * - Magic rekordu zapisywany na koncu, osobno: obecny magic = rekord
 *   kompletny. Rekord przerwany w polowie ma magic 0xFFFF i nie-0xFF dalej,
 *   wiec przy skanie sektor uznajemy za pelny i piszemy w nastepnym.
 * - CRC32 tematu, tresci i naglowka - dodatkowa kontrola.
 * - "Wyslane" bez NVS: bajt sent = 0xFF, po wyslaniu programowany na 0x00
 *   (NOR flash zmienia 1 -> 0 bez kasowania). Poza CRC.
 * Po restarcie flora_spool_init odtwarza stan skanem sektorow.
 *
 * CZAS. Rekord ma czas unix [ms], gdy zegar byl ustawiony. Bez zegara
 * zapisuje identyfikator rozruchu i czas od startu; przy wysylce
 * flora_spool_resolve_ts liczy czas unix, jesli to ten sam rozruch i zegar
 * juz jest. Deep sleep zegar zachowuje, wiec problem dotyczy tylko zimnego
 * startu bez sieci.
 *
 * WATKI. Brak blokad - wywolujacy trzyma jedna blokade na wszystkie wywolania.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FLORA_SPOOL_SECTOR     4096u
#define FLORA_SPOOL_TOPIC_MAX  64u    /**< bez prefiksu robota, np. "tele/power" */
#define FLORA_SPOOL_DATA_MAX   480u   /**< tresc JSON */

/** Operacje flasha. Adresy wzgledem poczatku obszaru. Zwracaja 0 = ok. */
typedef struct {
    int (*read)(void *ctx, uint32_t off, void *buf, size_t n);
    /** Zapis jak w NOR: bity moga tylko przejsc z 1 na 0. */
    int (*write)(void *ctx, uint32_t off, const void *buf, size_t n);
    /** Kasuje jeden sektor (wszystkie bajty = 0xFF); off wyrownany do sektora. */
    int (*erase)(void *ctx, uint32_t off);
    void    *ctx;
    uint32_t size;   /**< rozmiar obszaru, wielokrotnosc sektora, min. 2 sektory */
} flora_spool_flash_t;

/** Polozenie rekordu: sektor i offset w nim. */
typedef struct {
    uint32_t sector;
    uint32_t off;
} flora_spool_pos_t;

/** Rekord odczytany z bufora. */
typedef struct {
    flora_spool_pos_t pos;    /**< gdzie lezy (do flora_spool_mark_sent) */
    flora_spool_pos_t next;   /**< polozenie nastepnego */
    uint32_t seq;             /**< numer rekordu, rosnie */
    uint32_t boot;            /**< identyfikator rozruchu przy zapisie */
    uint32_t uptime_ms;       /**< czas od startu przy zapisie */
    uint64_t ts_ms;           /**< czas unix [ms]; 0 = zegar nieustawiony */
    char     topic[FLORA_SPOOL_TOPIC_MAX + 1];
    uint16_t len;
    uint8_t  data[FLORA_SPOOL_DATA_MAX + 1];   /**< zakonczone zerem */
} flora_spool_rec_t;

typedef struct {
    uint32_t stored;    /**< zapisane od startu */
    uint32_t sent;      /**< oznaczone jako wyslane od startu */
    uint32_t dropped;   /**< niewyslane, skasowane przy zawinieciu bufora */
    uint32_t bad;       /**< przerwane zapisy / zle CRC znalezione przy skanie */
    uint32_t errors;    /**< bledy operacji flasha */
} flora_spool_stats_t;

typedef struct {
    flora_spool_flash_t fl;
    uint32_t nsec;
    uint32_t boot;
    uint32_t head;        /**< sektor, do ktorego piszemy */
    uint32_t head_seq;    /**< jego numer */
    uint32_t start;       /**< najstarszy sektor lancucha */
    uint32_t count;       /**< sektorow w lancuchu (start..head) */
    uint32_t woff;        /**< offset zapisu w head; FLORA_SPOOL_SECTOR = pelny */
    flora_spool_pos_t tail;   /**< nie dalej niz najstarszy niewyslany rekord */
    uint32_t pending;     /**< niewyslane rekordy */
    uint32_t seq;         /**< numer nastepnego rekordu */
    bool     ready;
    flora_spool_stats_t st;
    uint8_t  buf[FLORA_SPOOL_SECTOR];
} flora_spool_t;

/**
 * Otwiera bufor: skan sektorow, odtworzenie konca i poczatku.
 * Pusty albo obcy obszar zostaje sformatowany (kasowany pierwszy sektor).
 * @param boot identyfikator tego rozruchu (np. losowy), != 0
 * @return 0 = ok, -1 = zle parametry, -2 = blad flasha
 */
int flora_spool_init(flora_spool_t *s, const flora_spool_flash_t *fl, uint32_t boot);

/**
 * Dopisuje rekord. Brak miejsca = kasowanie najstarszego sektora.
 * @param ts_ms czas unix [ms] albo 0, gdy zegar nieustawiony
 * @return 0 = ok, -1 = zle parametry (za dlugi temat/tresc), -2 = blad flasha
 */
int flora_spool_append(flora_spool_t *s, const char *topic, const void *data, size_t len,
                       uint64_t ts_ms, uint32_t uptime_ms);

/** Kursor na najstarszy niewyslany rekord (albo wczesniej). */
flora_spool_pos_t flora_spool_begin(const flora_spool_t *s);

/**
 * Nastepny niewyslany rekord od kursora; przesuwa kursor za niego.
 * @return false gdy brak kolejnych
 */
bool flora_spool_next(flora_spool_t *s, flora_spool_pos_t *cur, flora_spool_rec_t *out);

/**
 * Oznacza rekord jako wyslany. Sprawdza, czy pod pos nadal lezy ten sam
 * rekord (sektor mogl zostac skasowany przy zawinieciu).
 * @return 0 = ok, 1 = rekordu juz nie ma (nic nie zrobiono), -2 = blad flasha
 */
int flora_spool_mark_sent(flora_spool_t *s, const flora_spool_rec_t *rec);

/** Liczba niewyslanych rekordow. */
uint32_t flora_spool_pending(const flora_spool_t *s);

/**
 * Czas unix rekordu [ms].
 * @param boot_now   identyfikator obecnego rozruchu
 * @param uptime_now czas od startu teraz [ms]
 * @param now_ms     czas unix teraz [ms] albo 0, gdy zegara brak
 * @return false gdy czasu nie da sie ustalic
 */
bool flora_spool_resolve_ts(const flora_spool_rec_t *rec, uint32_t boot_now,
                            uint32_t uptime_now, uint64_t now_ms, uint64_t *out);

/* ---------- Polityka: co i jak czesto trafia do bufora ---------- */

#define FLORA_SPOOL_POLICY_MAX 16

typedef struct {
    const char *const *topics;   /**< dokladne tematy, np. "tele/power" */
    uint8_t  n;
    uint32_t gap_ms;             /**< najkrotszy odstep rekordow jednego tematu */
    uint32_t last_ms[FLORA_SPOOL_POLICY_MAX];
    bool     have[FLORA_SPOOL_POLICY_MAX];
} flora_spool_policy_t;

/** n <= FLORA_SPOOL_POLICY_MAX; tablica tematow musi zyc dalej. */
void flora_spool_policy_init(flora_spool_policy_t *p, const char *const *topics, uint8_t n,
                             uint32_t gap_ms);

/** true = zapisac ten temat teraz (i zapamietac czas). */
bool flora_spool_policy_take(flora_spool_policy_t *p, const char *topic, uint32_t now_ms);

/** Zapomina czasy (np. po powrocie polaczenia - pierwszy pomiar od razu). */
void flora_spool_policy_reset(flora_spool_policy_t *p);

#ifdef __cplusplus
}
#endif
