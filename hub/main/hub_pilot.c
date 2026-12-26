/**
 * @file hub_pilot.c
 * @brief Jazda do punktu na robocie, opis w hub_pilot.h.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "hub_autocfg.h"
#include "hub_drive.h"
#include "hub_nav.h"
#include "hub_ota.h"
#include "hub_params.h"
#include "hub_pilot.h"
#include "hub_safety.h"
#include "flora_motors.h"
#include "flora_area.h"
#include "flora_mqtt.h"
#include "flora_scan.h"
#include "flora_tagfix.h"

static const char *TAG = "pilot";

#define PERIOD_MS  50
#define FAULT_S    1.0f    /**< po tylu s przechylu albo ciszy glowicy koniec zadania */
#define HOLD_MS    300    /**< waznosc zadanej predkosci w hub_drive */

static SemaphoreHandle_t s_lock;
static flora_pilot_t     s_pilot;
static bool              s_started;

/* Skan palikow (pod s_lock). */
#define SCAN_REARM_MM 1000.0f     /**< kolejny skan "z niepewnosci" po tej drodze */
static flora_scan_t      s_scan;
static bool              s_scanning;
static bool              s_resume;      /**< po skanie wrocic do celu */
/* Poprawka z palika po dojezdzie (pod s_lock). Druga runda tylko wtedy, gdy
 * pierwsza przesunela poze tak, ze dojazd od nowa jest dluga jazda. */
#define FIX_AGAIN_MM  300.0f
static flora_tagfix_t    s_fix;
static bool              s_fixing;
static int               s_fix_round;
static float             s_fix_x, s_fix_y, s_fix_moved_mm;
static bool              s_goal_valid, s_goal_has_th;
static float             s_goal_x, s_goal_y, s_goal_th;
static float             s_since_scan_mm = SCAN_REARM_MM;
static float             s_last_x, s_last_y;
static bool              s_last_valid;

static const char *state_name(flora_pilot_state_t s)
{
    switch (s) {
    case FLORA_PILOT_TURN:   return "turn";
    case FLORA_PILOT_DRIVE:  return "drive";
    case FLORA_PILOT_FINAL:  return "final";
    case FLORA_PILOT_DONE:   return "done";
    case FLORA_PILOT_FAILED: return "failed";
    default:                 return "idle";
    }
}

static const char *fail_name(flora_pilot_fail_t f)
{
    switch (f) {
    case FLORA_PILOT_FAIL_NO_PROGRESS: return "no_progress";
    case FLORA_PILOT_FAIL_TIMEOUT:     return "timeout";
    case FLORA_PILOT_FAIL_CANCELLED:   return "cancelled";
    case FLORA_PILOT_FAIL_BLOCKED:     return "blocked";
    case FLORA_PILOT_FAIL_SAFETY:      return "safety";
    default:                           return "none";
    }
}

static void load_cfg(flora_pilot_cfg_t *c)
{
    *c = (flora_pilot_cfg_t)FLORA_PILOT_DEFAULT_CFG();
    hub_params_t p;
    hub_params_get(&p);
    c->track_mm   = p.track_mm;
    c->w_max_dps  = hub_autocfg_get(HUB_AC_P_WMAX);
    c->pos_tol_mm = hub_autocfg_get(HUB_AC_P_TOL_MM);
    c->avoid_n    = (int)hub_autocfg_get(HUB_AC_P_AVOID_N);
    c->avoid_len_mm = hub_autocfg_get(HUB_AC_P_AVOID_MM);
    c->stop_mm    = hub_autocfg_get(HUB_AC_G_FRONT_MM);   /* prog straznika */
    if (c->w_min_dps > c->w_max_dps) {
        c->w_min_dps = c->w_max_dps;
    }
    /* Kolo zewnetrzne w poprawce kursu jedzie szybciej niz srodek - zostawiamy
     * na to zapas ponizej pid_vmax, inaczej hub_drive przycialby zadana
     * i robot nie skrecalby tak, jak chce pilot. */
    const float turn_mm_s = c->w_max_dps * 0.017453292f * 0.5f * c->track_mm;
    float v = hub_autocfg_get(HUB_AC_P_VMAX);
    const float room = hub_drive_vmax() - turn_mm_s;
    if (v > room) {
        v = room;
    }
    if (v < c->v_min) {
        v = c->v_min;
    }
    c->v_max = v;
}

/** Wspolne warunki startu zadania. */
static esp_err_t precheck(void)
{
    if (!s_started || !hub_autocfg_on(HUB_AC_PILOT_EN)) {
        return ESP_ERR_NOT_ALLOWED;
    }
    if (!hub_drive_ready() || hub_drive_mode() != HUB_DRIVE_MODE_PID || !hub_nav_ready() ||
        flora_motors_is_stalled() || hub_ota_in_progress()) {
        return ESP_ERR_INVALID_STATE;
    }
    return ESP_OK;
}

/**
 * Cel musi lezec w obszarze roboczym pomniejszonym o margines. Prostokat jest
 * wypukly, wiec wystarczy sprawdzic cel: jazda od srodka do celu w srodku
 * zostaje w srodku. Robot stojacy poza obszarem moze wrocic do niego.
 * Bez obszaru (plansza w domu) cel nie jest sprawdzany.
 */
static esp_err_t area_check(float x_mm, float y_mm)
{
    hub_area_t a;
    const hub_area_src_t src = hub_autocfg_area_eff(&a);
    if (src == HUB_AREA_NONE) {
        return ESP_OK;
    }
    const flora_area_t fa = { a.xmin, a.ymin, a.xmax, a.ymax };
    if (!flora_area_allows(&fa, HUB_AREA_MARGIN_MM, x_mm, y_mm)) {
        ESP_LOGW(TAG, "cel (%.0f, %.0f) mm poza obszarem roboczym (%s: x %.0f..%.0f, "
                      "y %.0f..%.0f, margines %.0f) - odrzucony",
                 x_mm, y_mm, hub_autocfg_area_src_name(src), a.xmin, a.xmax, a.ymin, a.ymax,
                 HUB_AREA_MARGIN_MM);
        return ESP_ERR_NOT_ALLOWED;
    }
    return ESP_OK;
}

/** Punkty objazdu tez musza lezec w obszarze roboczym. */
static void set_area_locked(void)
{
    hub_area_t a;
    if (hub_autocfg_area_eff(&a) != HUB_AREA_NONE) {
        const flora_area_t fa = { a.xmin, a.ymin, a.xmax, a.ymax };
        flora_pilot_set_area(&s_pilot, &fa, HUB_AREA_MARGIN_MM);
    } else {
        flora_pilot_set_area(&s_pilot, NULL, 0.0f);
    }
}

/** Straznik i kamera przeszkod dla wymijania. */
static void sense_locked(void)
{
    uint8_t sec[FLORA_GUARD_SECTORS];
    float fov = 0.0f;
    const bool view = hub_safety_view(sec, &fov);
    flora_pilot_sense(&s_pilot, hub_safety_fwd_blocked(), view ? sec : NULL, fov);
}

esp_err_t hub_pilot_goto(float x_mm, float y_mm)
{
    esp_err_t err = precheck();
    if (err == ESP_OK) {
        err = area_check(x_mm, y_mm);
    }
    if (err != ESP_OK) {
        return err;
    }
    flora_pilot_cfg_t cfg;
    load_cfg(&cfg);
    xSemaphoreTake(s_lock, portMAX_DELAY);
    flora_pilot_set_cfg(&s_pilot, &cfg);
    set_area_locked();
    flora_pilot_goto(&s_pilot, x_mm, y_mm);
    s_scanning = s_resume = s_fixing = false;
    s_fix_round = 0;
    s_goal_valid = true; s_goal_has_th = false;
    s_goal_x = x_mm; s_goal_y = y_mm;
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "cel (%.0f, %.0f) mm, v %.0f mm/s", x_mm, y_mm, cfg.v_max);
    return ESP_OK;
}

esp_err_t hub_pilot_goto_pose(float x_mm, float y_mm, float th_deg)
{
    esp_err_t err = precheck();
    if (err == ESP_OK) {
        err = area_check(x_mm, y_mm);
    }
    if (err != ESP_OK) {
        return err;
    }
    flora_pilot_cfg_t cfg;
    load_cfg(&cfg);
    xSemaphoreTake(s_lock, portMAX_DELAY);
    flora_pilot_set_cfg(&s_pilot, &cfg);
    set_area_locked();
    flora_pilot_goto_pose(&s_pilot, x_mm, y_mm, th_deg);
    s_scanning = s_resume = s_fixing = false;
    s_fix_round = 0;
    s_goal_valid = true; s_goal_has_th = true;
    s_goal_x = x_mm; s_goal_y = y_mm; s_goal_th = th_deg;
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "cel (%.0f, %.0f) mm, kurs %.0f st", x_mm, y_mm, th_deg);
    return ESP_OK;
}

esp_err_t hub_pilot_turn(float th_deg)
{
    esp_err_t err = precheck();
    if (err != ESP_OK) {
        return err;
    }
    flora_pilot_cfg_t cfg;
    load_cfg(&cfg);
    xSemaphoreTake(s_lock, portMAX_DELAY);
    flora_pilot_set_cfg(&s_pilot, &cfg);
    flora_pilot_turn(&s_pilot, th_deg);
    s_scanning = s_resume = s_fixing = false;
    s_goal_valid = false;
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "obrot do %.0f st", th_deg);
    return ESP_OK;
}

/** Koniec wszystkiego, co robi pilot. Na postoju przy paliku sam pilot stoi
 *  juz w DONE, a cel nie jest zaliczony - stad jawne "przerwane". */
static void cancel_locked(void)
{
    if (s_fixing && !flora_pilot_busy(&s_pilot)) {
        s_pilot.state = FLORA_PILOT_FAILED;
        s_pilot.fail = FLORA_PILOT_FAIL_CANCELLED;
    }
    flora_pilot_cancel(&s_pilot);
    s_scanning = s_resume = s_fixing = false;
}

void hub_pilot_cancel(void)
{
    if (!s_started) {
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    const bool was_busy = flora_pilot_busy(&s_pilot) || s_scanning || s_fixing;
    cancel_locked();
    s_goal_valid = false;
    xSemaphoreGive(s_lock);
    if (was_busy) {
        /* Naped zatrzyma zadanie pilota w najblizszym takcie (widzi zmiane
         * stanu); tu nie ruszamy silnikow, bo przerywa nas zwykle reczna
         * komenda jazdy, ktora zaraz zada wlasna moc. */
        ESP_LOGW(TAG, "zadanie przerwane");
    }
}

flora_pilot_state_t hub_pilot_state(flora_pilot_fail_t *fail)
{
    if (!s_started) {
        if (fail) *fail = FLORA_PILOT_FAIL_NONE;
        return FLORA_PILOT_IDLE;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    /* W trakcie skanu zajety - misja nie moze wziac postoju za dojazd. */
    const flora_pilot_state_t st = (s_scanning || s_fixing) ? FLORA_PILOT_TURN : s_pilot.state;
    if (fail) {
        *fail = s_pilot.fail;
    }
    xSemaphoreGive(s_lock);
    return st;
}

/** Start skanu. Zaklada trzymana blokade. */
static void scan_begin_locked(float th_deg, bool resume)
{
    flora_scan_start(&s_scan, th_deg, hub_autocfg_get(HUB_AC_P_SCAN_STEP),
                     hub_autocfg_get(HUB_AC_P_SCAN_DWELL));
    s_scanning = true;
    s_resume = resume;
    s_since_scan_mm = 0.0f;
    flora_pilot_cancel(&s_pilot);      /* obroty skanu zleca on sam */
    s_pilot.state = FLORA_PILOT_IDLE;
}

/** Jazda do zapamietanego celu (po skanie albo poprawce). Zaklada blokade. */
static void goal_again_locked(void)
{
    if (s_goal_has_th) {
        flora_pilot_goto_pose(&s_pilot, s_goal_x, s_goal_y, s_goal_th);
    } else {
        flora_pilot_goto(&s_pilot, s_goal_x, s_goal_y);
    }
}

/** Poczatek poprawki z palika; false = wylaczona, juz byla albo brak palika. */
static bool fix_begin_locked(const hub_nav_pose_t *pose)
{
    const int want = (int)hub_autocfg_get(HUB_AC_P_FIX);
    if (want <= 0 || s_fix_round >= 2 || (s_fix_round == 1 && s_fix_moved_mm < FIX_AGAIN_MM)) {
        return false;
    }
    float x[HUB_NAV_MAX_TAGS], y[HUB_NAV_MAX_TAGS];
    const int n = hub_nav_tag_points(x, y, HUB_NAV_MAX_TAGS);
    const flora_tagfix_cfg_t cfg = FLORA_TAGFIX_DEFAULT_CFG();
    if (!flora_tagfix_start(&s_fix, &cfg, want, x, y, n, pose->x_mm, pose->y_mm, pose->th_deg)) {
        return false;
    }
    s_fix_round++;
    s_fix_x = pose->x_mm; s_fix_y = pose->y_mm;
    s_fix_moved_mm = 0.0f;
    s_fixing = true;
    return true;
}

esp_err_t hub_pilot_scan(void)
{
    esp_err_t err = precheck();
    if (err != ESP_OK) {
        return err;
    }
    hub_nav_pose_t pose;
    if (!hub_nav_get(0, &pose)) {
        return ESP_ERR_INVALID_STATE;
    }
    flora_pilot_cfg_t cfg;
    load_cfg(&cfg);
    xSemaphoreTake(s_lock, portMAX_DELAY);
    flora_pilot_set_cfg(&s_pilot, &cfg);
    s_goal_valid = false;
    scan_begin_locked(pose.th_deg, false);
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "skan palikow: co %.0f st, postoj %.1f s", hub_autocfg_get(HUB_AC_P_SCAN_STEP),
             hub_autocfg_get(HUB_AC_P_SCAN_DWELL));
    return ESP_OK;
}

esp_err_t hub_pilot_cmd_goto(const char *arg)
{
    if (strcmp(arg, "stop") == 0) {
        hub_pilot_cancel();
        return ESP_OK;
    }
    char *end;
    const float x = strtof(arg, &end);
    if (end == arg || *end != ' ' || !isfinite(x)) {
        return ESP_ERR_INVALID_ARG;
    }
    const char *p = end;
    const float y = strtof(p, &end);
    if (end == p || !isfinite(y)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (*end == 0) {
        return hub_pilot_goto(x, y);
    }
    if (*end != ' ') {
        return ESP_ERR_INVALID_ARG;
    }
    p = end;
    const float th = strtof(p, &end);
    if (end == p || *end || !isfinite(th)) {
        return ESP_ERR_INVALID_ARG;
    }
    return hub_pilot_goto_pose(x, y, th);
}

esp_err_t hub_pilot_cmd_turn(const char *arg)
{
    char *end;
    const float th = strtof(arg, &end);
    if (end == arg || *end || !isfinite(th)) {
        return ESP_ERR_INVALID_ARG;
    }
    return hub_pilot_turn(th);
}

static void publish(const flora_pilot_out_t *o, const hub_nav_pose_t *pose)
{
    if (!flora_mqtt_is_connected()) {
        return;
    }
    hub_area_t a;
    const char *area_src = hub_autocfg_area_src_name(hub_autocfg_area_eff(&a));
    flora_mqtt_publish_fmt("tele/pilot", 0, false,
                           "{\"state\":\"%s\",\"fail\":\"%s\",\"dist_mm\":%.0f,\"err_deg\":%.1f,"
                           "\"v_l\":%.0f,\"v_r\":%.0f,\"x_mm\":%.0f,\"y_mm\":%.0f,\"th_deg\":%.1f,"
                           "\"area_src\":\"%s\",\"detour\":%d,\"avoids\":%d}",
                           state_name(o->state), fail_name(o->fail), o->dist_mm, o->err_deg,
                           o->v_l, o->v_r, pose->x_mm, pose->y_mm, pose->th_deg, area_src, o->detour ? 1 : 0, o->avoids);
}

static void pilot_task(void *arg)
{
    TickType_t wake = xTaskGetTickCount();
    int64_t prev_us = esp_timer_get_time();
    bool was_busy = false;
    float fault_s = 0.0f;
    uint32_t tick = 0;

    for (;; tick++) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(PERIOD_MS));
        const int64_t now = esp_timer_get_time();
        const float dt = (float)(now - prev_us) / 1e6f;
        prev_us = now;

        xSemaphoreTake(s_lock, portMAX_DELAY);
        bool busy = flora_pilot_busy(&s_pilot) || s_scanning || s_fixing;
        if (!busy && !was_busy) {
            xSemaphoreGive(s_lock);
            continue;
        }

        hub_nav_pose_t pose = { 0 };
        flora_pilot_out_t o = s_pilot.last;
        o.state = s_pilot.state;
        o.fail = s_pilot.fail;
        bool stop_motors = false;      /* postoj w skanie: kola stoja */
        bool scan_done = false;
        bool fix_started = false, fix_done = false;
        if (busy) {
            /* Wylaczenie przelacznika, utyk, zmiana trybu albo OTA w trakcie
             * jazdy koncza zadanie - to nie sa stany do przeczekania. */
            if (!hub_autocfg_on(HUB_AC_PILOT_EN) || flora_motors_is_stalled() ||
                hub_drive_mode() != HUB_DRIVE_MODE_PID || hub_ota_in_progress() ||
                !hub_nav_get(0, &pose)) {
                cancel_locked();
                o.state = s_pilot.state;
                o.fail = s_pilot.fail;
                o.v_l = o.v_r = 0.0f;
            } else if (hub_safety_fault()) {
                /* Bez objazdow i obrotow: robot staje od razu, a po FAULT_S
                 * zadanie przepada (krotsza przerwe w danych przeczekuje). */
                stop_motors = true;
                o.v_l = o.v_r = 0.0f;
                fault_s += dt;
                if (fault_s >= FAULT_S) {
                    cancel_locked();
                    s_goal_valid = false;
                    s_pilot.state = FLORA_PILOT_FAILED;
                    s_pilot.fail = FLORA_PILOT_FAIL_SAFETY;
                }
                /* W poprawce z palika i skanie sam pilot stoi juz w DONE. */
                o.state = s_scanning || s_fixing ? FLORA_PILOT_TURN : s_pilot.state;
                o.fail = s_pilot.fail;
            } else {
                fault_s = 0.0f;
                /* Droga od ostatniego skanu - zeby bez palikow nie skanowal w kolko. */
                if (s_last_valid) {
                    s_since_scan_mm += hypotf(pose.x_mm - s_last_x, pose.y_mm - s_last_y);
                }
                s_last_x = pose.x_mm; s_last_y = pose.y_mm; s_last_valid = true;

                if (s_scanning) {
                    const bool turning = flora_pilot_busy(&s_pilot);
                    if (turning) {
                        o = flora_pilot_update(&s_pilot, pose.x_mm, pose.y_mm, pose.th_deg, dt);
                    }
                    const flora_scan_out_t so = flora_scan_update(&s_scan, dt, !flora_pilot_busy(&s_pilot));
                    if (so.turn) {
                        flora_pilot_turn(&s_pilot, so.th_deg);
                    }
                    if (so.done) {
                        s_scanning = false;
                        scan_done = true;
                        if (s_resume && s_goal_valid) {
                            s_resume = false;
                            goal_again_locked();
                        } else {
                            s_pilot.state = FLORA_PILOT_DONE;
                            s_goal_valid = false;
                        }
                    }
                    if (!flora_pilot_busy(&s_pilot)) {
                        stop_motors = true;
                        o.v_l = o.v_r = 0.0f;
                    }
                    o.state = s_scanning ? FLORA_PILOT_TURN : s_pilot.state;
                } else if (s_fixing) {
                    if (flora_pilot_busy(&s_pilot)) {
                        o = flora_pilot_update(&s_pilot, pose.x_mm, pose.y_mm, pose.th_deg, dt);
                    }
                    const flora_tagfix_out_t fo =
                        flora_tagfix_update(&s_fix, dt, !flora_pilot_busy(&s_pilot), pose.x_mm,
                                            pose.y_mm, pose.th_deg, pose.n_tag, pose.n_rej);
                    if (fo.turn) {
                        flora_pilot_turn(&s_pilot, fo.th_deg);
                    }
                    if (fo.done) {
                        s_fixing = false;
                        fix_done = true;
                        s_fix_moved_mm = hypotf(pose.x_mm - s_fix_x, pose.y_mm - s_fix_y);
                        /* Dojazd od nowa: w tolerancji konczy sie od razu, a po
                         * obrocie na palik ustawia jeszcze zadany kurs. */
                        goal_again_locked();
                    }
                    /* Postoj; w takcie zlecenia ruchu predkosc policzy dopiero nastepny. */
                    if (!flora_pilot_busy(&s_pilot) || fo.turn || fo.done) {
                        stop_motors = true;
                        o.v_l = o.v_r = 0.0f;
                    }
                    o.state = FLORA_PILOT_TURN;
                    o.fail = FLORA_PILOT_FAIL_NONE;
                } else {
                    sense_locked();
                    const int avoids = s_pilot.avoids;
                    o = flora_pilot_update(&s_pilot, pose.x_mm, pose.y_mm, pose.th_deg, dt);
                    if (o.avoids != avoids && o.detour) {
                        ESP_LOGW(TAG, "przeszkoda - objazd %d (limit %d bez zblizenia) przez (%.0f, %.0f)",
                                 o.avoids, s_pilot.cfg.avoid_n, s_pilot.wx, s_pilot.wy);
                    }
                    const float sig = hub_autocfg_get(HUB_AC_P_SCAN_SIGMA);
                    if (o.state == FLORA_PILOT_DONE && s_goal_valid && fix_begin_locked(&pose)) {
                        o.state = FLORA_PILOT_TURN;
                        o.v_l = o.v_r = 0.0f;
                        stop_motors = true;
                        fix_started = true;
                    } else if (o.state == FLORA_PILOT_DONE && s_goal_valid &&
                               hub_autocfg_on(HUB_AC_P_SCAN_STOP) &&
                               !(s_fix_round > 0 && s_fix.seen > 0)) {
                        /* Dojechal: najpierw rozejrzec sie za palikami. */
                        scan_begin_locked(pose.th_deg, false);
                        o.state = FLORA_PILOT_TURN;
                        o.v_l = o.v_r = 0.0f;
                        stop_motors = true;
                        ESP_LOGI(TAG, "dojazd - skan palikow");
                    } else if (flora_pilot_busy(&s_pilot) && sig > 0.0f && s_goal_valid &&
                               pose.spos_mm > sig && s_since_scan_mm >= SCAN_REARM_MM) {
                        scan_begin_locked(pose.th_deg, true);
                        o.state = FLORA_PILOT_TURN;
                        o.v_l = o.v_r = 0.0f;
                        stop_motors = true;
                        ESP_LOGW(TAG, "niepewnosc pozycji %.0f mm > %.0f - staje i skanuje",
                                 pose.spos_mm, sig);
                    }
                }
            }
            busy = flora_pilot_busy(&s_pilot) || s_scanning || s_fixing;
        } else {
            hub_nav_get(0, &pose);
        }
        if (!busy) {
            fault_s = 0.0f;
        }
        xSemaphoreGive(s_lock);

        if (busy) {
            if (stop_motors) {
                hub_drive_stop();
            } else {
                /* Odmowa straznika (NOT_ALLOWED) to nie blad pilota: stoi,
                 * a po avoid_wait_s pilot sam robi objazd (albo konczy
                 * no_progress, gdy wymijanie wylaczone). */
                const esp_err_t err = hub_drive_set_speed_hold(o.v_l, o.v_r, HOLD_MS);
                if (err != ESP_OK && err != ESP_ERR_NOT_ALLOWED) {
                    hub_pilot_cancel();
                }
            }
            if (fix_started) {
                ESP_LOGI(TAG, "dojazd (%.0f, %.0f) %.1f st - obracam sie na palik",
                         pose.x_mm, pose.y_mm, pose.th_deg);
            }
            if (fix_done) {
                if (s_fix.seen > 0) {
                    ESP_LOGI(TAG, "poprawka z palika: pozycja przesunieta o %.0f mm (%.0f, %.0f)",
                             s_fix_moved_mm, pose.x_mm - s_fix_x, pose.y_mm - s_fix_y);
                } else {
                    ESP_LOGW(TAG, "poprawka: nie widze zadnego palika, zostaje pozycja z jazdy");
                }
            }
            if (scan_done) {
                ESP_LOGI(TAG, "skan zakonczony, poza (%.0f, %.0f) %.0f st, +-%.0f mm",
                         pose.x_mm, pose.y_mm, pose.th_deg, pose.spos_mm);
            }
            if (tick % (500 / PERIOD_MS) == 0) {
                publish(&o, &pose);
            }
        } else {
            /* Koniec zadania (takze przerwanego). Reczna jazda, ktora nas
             * przerwala, zadala juz wlasna predkosc - wtedy nie zatrzymujemy. */
            if (o.fail != FLORA_PILOT_FAIL_CANCELLED) {
                hub_drive_stop();
            }
            ESP_LOGI(TAG, "koniec: %s%s%s, poza (%.0f, %.0f) %.0f st",
                     state_name(o.state),
                     o.state == FLORA_PILOT_FAILED ? " / " : "",
                     o.state == FLORA_PILOT_FAILED ? fail_name(o.fail) : "",
                     pose.x_mm, pose.y_mm, pose.th_deg);
            publish(&o, &pose);
        }
        was_busy = busy;
    }
}

esp_err_t hub_pilot_start(void)
{
    if (s_started) {
        return ESP_ERR_INVALID_STATE;
    }
    s_lock = xSemaphoreCreateMutex();
    if (!s_lock) {
        return ESP_ERR_NO_MEM;
    }
    flora_pilot_cfg_t cfg = FLORA_PILOT_DEFAULT_CFG();
    flora_pilot_init(&s_pilot, &cfg);
    if (xTaskCreate(pilot_task, "pilot", 4096, NULL, 5, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    s_started = true;
    return ESP_OK;
}
