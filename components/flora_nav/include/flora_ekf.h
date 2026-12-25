/**
 * @file flora_ekf.h
 * @brief Rozszerzony filtr Kalmana pozycji robota (bryla).
 *
 * Czysty C bez zaleznosci od ESP-IDF - sprawdzany na komputerze
 * (host/test.c) na symulacji kwadratu 5 x 5 m.
 *
 * ================= STAN =================
 *   x[0] = x      [mm]  pozycja w ukladzie mapy
 *   x[1] = y      [mm]
 *   x[2] = theta  [rad] kat osi +X robota, CCW od osi X mapy, (-pi, pi]
 *   x[3] = b      [rad] kurs kompasowy osi X mapy, (-pi, pi]
 *
 * b laczy wszystko, co rozni kurs z glowicy od kata w mapie: polnoc
 * magnetyczna, montaz glowicy na maszcie i obrot samej mapy (mape
 * wyznaczaja paliki ze znacznikami, nie polnoc). Bez znacznikow b stoi
 * w miejscu i niczego nie psuje; znaczniki je dostrajaja.
 *
 * ================= KONWENCJE =================
 * Robot: +X = przod (D-037), +Y w lewo, kat dodatni CCW (matematycznie).
 * Kursy z glowicy i kompasu slonecznego sa KOMPASOWE: CW od polnocy.
 * Obrot robota CCW o d zmniejsza kurs o d, wiec model pomiaru kursu:
 *
 *     psi = b - theta   (mod 2 pi)
 *
 * ================= KROKI =================
 *  predict_odom   przyrosty drog kol z enkoderow, model napedu
 *                 roznicowego. Szum na kolo, proporcjonalny do drogi:
 *                 sigma^2 = k * |ds|. Poslizg na trawie w skretach
 *                 wychodzi z tego sam, bo w skrecie kola jada w przeciwne
 *                 strony i rozjazd daje duzy przyrost niepewnosci theta.
 *  update_heading kurs z glowicy albo z kompasu slonecznego, pomiar 1D.
 *  update_tag     odleglosc i kat do znacznika o znanym polozeniu, 2D.
 *
 * Kazda aktualizacja przechodzi bramke Mahalanobisa: pomiar zbyt daleki
 * od przewidywania (wzgledem niepewnosci) jest odrzucany i liczony.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FLORA_EKF_N 4

enum { FLORA_EKF_X, FLORA_EKF_Y, FLORA_EKF_TH, FLORA_EKF_B };

typedef struct {
    float track_mm;   /**< rozstaw kol (efektywny, z UMBmark) */
    float k_l;        /**< wariancja drogi lewego kola na mm drogi [mm^2/mm] */
    float k_r;        /**< to samo dla prawego */
    float q_b;        /**< bladzenie b [rad^2/s] - zaklocenia magnetyczne */
    float gate_1d;    /**< prog chi^2 dla pomiaru 1D (6.63 = 99%) */
    float gate_2d;    /**< prog chi^2 dla pomiaru 2D (9.21 = 99%) */
    /**
     * Wyjscie z blokady bramki kursu: po tylu odrzuceniach kursu Z RZEDU
     * pomiar jest przyjmowany po powiekszeniu niepewnosci o kwadrat innowacji.
     * KTOREJ niepewnosci - rozstrzyga zyroskop (22.11.2026):
     *  - zyroskop dziala (flora_ekf_observe_gyro w ostatnich ~2 s): obrot
     *    robota jest potwierdzony przez kola i zyro, wiec uparcie inny kurs
     *    bezwzgledny znaczy, ze przesunelo sie ODNIESIENIE (magnetometr
     *    przestawil kurs glowicy, zaklocenie) - rosnie niepewnosc b, theta
     *    i pozycja zostaja. Kierunek bezwzgledny nie nadpisuje wzglednego.
     *  - bez zyroskopu: jak dawniej rosnie theta - kola mogly sie slizgac
     *    i nic innego tego nie zobaczy.
     * 0 = wylaczone.
     */
    uint16_t heading_recover_n;
    /**
     * To samo dla palikow: po tylu ZGODNYCH ze soba odrzuceniach tego samego
     * palika z rzedu rosnie niepewnosc x, y i pomiar wchodzi. Bez tego robot
     * po poslizgu stal i odrzucal dobry palik bez konca (25.12.2026: 32 cm
     * bledu, sigma 7 cm). Pojedynczy bledny odczyt dalej odpada, a przyjety
     * inny palik zeruje licznik - wtedy zle jest polozenie w mapie. 0 = wyl.
     */
    uint16_t tag_recover_n;
    /**
     * Martwa strefa niezgodnosci obrotu kola vs zyroskop [rad], liczonej
     * od ostatniego przyjetego kursu (flora_ekf_observe_gyro). Pokrywa
     * opoznienie ATTITUDE na poczatku i koncu skretu oraz resztkowy dryf.
     */
    float gyro_deadband_rad;
} flora_ekf_cfg_t;

#define FLORA_EKF_DEFAULT_CFG()      \
    {                                \
        .track_mm = 390.0f,          \
        .k_l      = 0.5f,            \
        .k_r      = 0.5f,            \
        .q_b      = 3e-6f,           \
        .gate_1d  = 6.63f,           \
        .gate_2d  = 9.21f,           \
        .heading_recover_n = 10,     \
        .tag_recover_n = 3,          \
        .gyro_deadband_rad = 0.035f, \
    }

typedef struct {
    flora_ekf_cfg_t cfg;
    float x[FLORA_EKF_N];
    float P[FLORA_EKF_N][FLORA_EKF_N];

    uint32_t n_heading;   /**< przyjete pomiary kursu */
    uint32_t n_tag;       /**< przyjete pomiary znacznikow */
    uint32_t n_rejected;  /**< odrzucone przez bramke */
    uint32_t n_recovered; /**< wyjscia z blokady kursu (heading_recover_n) */
    uint32_t n_recovered_b; /**< z tego przez przesuniecie b (zyroskop dzialal) */
    uint16_t gyro_ticks;  /**< ile krokow predykcji temu byl zyroskop; 0 = brak */
    uint16_t heading_reject_run;  /**< odrzucenia kursu z rzedu */

    /* wyjscie z blokady palikow (tag_recover_n) */
    uint16_t tag_reject_run;
    float    tag_rej_x, tag_rej_y;   /**< ktory palik */
    float    tag_rej_d, tag_rej_b;   /**< jego ostatnia innowacja [mm, rad] */
    uint32_t n_tag_recovered;
    float    fix_x, fix_y;           /**< gdzie ostatnio pozycja byla pewna (palik, reset) */
    float    tag_shift_mm;           /**< o ile przesunelo ostatnie wyjscie */

    /* niezgodnosc kola vs zyroskop od ostatniego przyjetego kursu */
    float    last_dth;      /**< obrot z odometrii w ostatniej predykcji [rad] */
    float    gyro_mis;      /**< suma (obrot kol - obrot zyro) [rad] */
    float    gyro_applied;  /**< wariancja juz dodana do P theta z tego tytulu */
} flora_ekf_t;

/**
 * Start: robot w (0, 0, 0) mapy z zerowa niepewnoscia pozycji - mapa
 * zaczyna sie tam, gdzie robot stoi. b nieznane (sigma = pi), wiec
 * pierwszy pomiar kursu ustawi je praktycznie w calosci.
 */
void flora_ekf_init(flora_ekf_t *ekf, const flora_ekf_cfg_t *cfg);

/**
 * Ustawia pozycje i kat (np. robot postawiony w znanym miejscu).
 * Zeruje korelacje z b; wartosc b zostaje.
 *
 * @param forget_b  true: niepewnosc b wraca do pi. Potrzebne, gdy nowe theta
 *                  nie zgadza sie ze starym b (b = psi + theta) - inaczej
 *                  kazdy pomiar kursu wypada poza bramka. Pierwszy pomiar
 *                  kursu po resecie ustawia wtedy b od nowa.
 */
void flora_ekf_set_pose(flora_ekf_t *ekf, float x_mm, float y_mm, float th_rad,
                        float sigma_xy_mm, float sigma_th_rad, bool forget_b);

/**
 * Krok predykcji z odometrii.
 *
 * @param ds_l, ds_r  przyrost drogi kol od poprzedniego kroku [mm], ze znakiem
 * @param dt_s        czas kroku - tylko do bladzenia b
 */
void flora_ekf_predict_odom(flora_ekf_t *ekf, float ds_l, float ds_r, float dt_s);

/**
 * Krok predykcji: DROGA z kol, OBROT z zyroskopu (22.11.2026).
 *
 * Lekki poslizg kola (trawa, skret) psuje przede wszystkim kat liczony
 * z roznicy drog kol, a blad kata rosnie z kazdym metrem w bok. Zyroskop
 * nie ma poslizgu - mierzy prawdziwy obrot robota. Droga srodka (srednia
 * obu kol) jest na poslizg duzo mniej wrazliwa. Slaboscia zyroskopu jest
 * dryf; ten idzie w var_dth.
 *
 * @param dth_gyro_rad  obrot w tym kroku, CCW dodatni (MINUS przyrost
 *                      kursu kompasowego z glowicy)
 * @param var_dth       wariancja obrotu [rad^2] (szum + dryf + blad skali)
 */
void flora_ekf_predict_odom_gyro(flora_ekf_t *ekf, float ds_l, float ds_r,
                                 float dth_gyro_rad, float var_dth, float dt_s);

/**
 * Krok predykcji BEZ odometrii - do porownania wariantow w terenie.
 *
 * Odometria to w tym filtrze krok predykcji, nie zwykly pomiar, wiec jej
 * "wylaczenie" wymaga innego modelu ruchu. Tu najprostszy: poza stoi
 * w miejscu, a niepewnosc rosnie z czasem (bladzenie losowe). Pozycja
 * zmienia sie wtedy tylko po znacznikach, kat po pomiarach kursu.
 *
 * @param q_xy  przyrost wariancji pozycji [mm^2/s], rzad (predkosc)^2
 * @param q_th  przyrost wariancji kata [rad^2/s]
 */
void flora_ekf_predict_static(flora_ekf_t *ekf, float dt_s, float q_xy, float q_th);

/**
 * Obrot z zyroskopu w tym samym kroku co ostatnie predict_odom.
 *
 * Nie poprawia theta, tylko ocenia odometrie: kola moga sie slizgac,
 * zyroskop nie. Gdy suma (obrot kol - obrot zyro) od ostatniego przyjetego
 * kursu wyjdzie poza martwa strefe, P theta rosnie o jej kwadrat - blad
 * systematyczny (poslizg w skrecie) dostaje wtedy realna niepewnosc
 * i najblizszy pomiar kursu przechodzi bramke od razu, bez czekania
 * na heading_recover_n.
 *
 * @param dth_gyro_rad  obrot w ukladzie mapy (CCW dodatni), czyli MINUS
 *                      przyrost kursu kompasowego z glowicy
 */
void flora_ekf_observe_gyro(flora_ekf_t *ekf, float dth_gyro_rad);

/**
 * Pomiar kursu kompasowego (glowica albo slonce).
 *
 * @param psi_rad    kurs CW od polnocy (dowolny zakres, zawijany)
 * @param sigma_rad  odchylenie standardowe pomiaru
 * @return true gdy przyjety, false gdy odrzucony przez bramke
 */
bool flora_ekf_update_heading(flora_ekf_t *ekf, float psi_rad, float sigma_rad);

/**
 * Kompas i kola rozeszly sie o `rad` i nie wiadomo, kto ma racje: theta i b
 * zostaja, ale staja sie WSPOLNIE niepewne (psi = b - theta bez zmian).
 * Pozycja tez: blad kursu na drodze od ostatniego palika to blad w bok.
 * Rozstrzygaja paliki. Bez tego filtr byl pewny zlego kursu (25.12.2026: 18 st)
 * i odczyt palika zamienial blad kursu na blad y.
 */
void flora_ekf_doubt_heading(flora_ekf_t *ekf, float rad);

/**
 * Pomiar znacznika o znanym polozeniu.
 *
 * @param tag_x_mm, tag_y_mm  polozenie palika w mapie
 * @param cam_x_mm, cam_y_mm  polozenie kamery w ukladzie robota
 * @param d_mm                zmierzona odleglosc kamera-znacznik
 * @param beta_rad            kat do znacznika od osi +X robota, CCW
 *                            (flora_tags podaje dodatni W PRAWO - zmien znak)
 */
bool flora_ekf_update_tag(flora_ekf_t *ekf, float tag_x_mm, float tag_y_mm,
                          float cam_x_mm, float cam_y_mm,
                          float d_mm, float beta_rad,
                          float sigma_d_mm, float sigma_beta_rad);

/**
 * Najwieksze odchylenie standardowe pozycji [mm] - pierwiastek z wiekszej
 * wartosci wlasnej bloku xy macierzy P. Gdy przekroczy prog, robot
 * powinien stanac i szukac znacznikow.
 */
float flora_ekf_pos_sigma_max(const flora_ekf_t *ekf);

/** Zawija kat do (-pi, pi]. */
float flora_ekf_wrap(float a);

#ifdef __cplusplus
}
#endif
