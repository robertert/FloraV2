/**
 * @file flora_board.h
 * @brief Mapa pinow jednostki dolnej (bryla): ESP32-S3 DevKitC-1 N16R8.
 *
 * Jedno miejsce prawdy dla pinoutu. Zmieniasz tu, nie w sterownikach.
 *
 * Piny, ktorych NIE wolno uzywac na tej plytce:
 *   0, 3, 45, 46  - strapping (stan przy boot decyduje o trybie startu)
 *   19, 20        - USB D-/D+
 *   35, 36, 37    - PSRAM (wariant N16R8)
 *   43, 44        - UART0 (konsola, idf.py monitor)
 *   38, 48        - dioda RGB
 */
#pragma once

#include "driver/gpio.h"

/* ---- Naped: Cytron MDD10A (PWM + DIR, logika 3,3V) ----
 * Przypisanie do KOL, nie do opisu na plytce: w obudowie docelowej silniki
 * sa podlaczone na krzyz wzgledem platformy testowej. Ustalone 23.12.2026
 * z telemetrii: przy 4/5 jako lewym komenda do przodu dawala jazde do tylu
 * (oba enkodery malaly), a obrot szedl we wlasciwa strone. */
#define FLORA_PIN_MOTOR_L_PWM GPIO_NUM_6
#define FLORA_PIN_MOTOR_L_DIR GPIO_NUM_7
#define FLORA_PIN_MOTOR_R_PWM GPIO_NUM_4
#define FLORA_PIN_MOTOR_R_DIR GPIO_NUM_5

/* ---- Enkodery Halla JGB37-520, 11 PPR na wale silnika ----
 * Przypisanie do KOL, nie do opisu na plytce: na docelowej plytce lewe
 * kolo siedzi na 17/18, prawe na 15/16. Ustalone 15.11.2026 z telemetrii
 * (komenda + zyroskop glowicy + enkodery): przy 15/16 jako lewym jazda do
 * przodu dawala -86 / +99 mm/s, a obrot w lewo -68 / -71. */
#define FLORA_PIN_ENC_L_A GPIO_NUM_17
#define FLORA_PIN_ENC_L_B GPIO_NUM_18
#define FLORA_PIN_ENC_R_A GPIO_NUM_15
#define FLORA_PIN_ENC_R_B GPIO_NUM_16

/* ---- Kierunki (docelowa plytka logiki) ----
 * Jedno miejsce dla aplikacji i bringupow. Sprawdzenie po zmianie kabli:
 *   cmd/drive_power "30 30"  -> robot jedzie DO PRZODU (strona masztu, +X),
 *                               jesli do tylu - odwroc oba MOTOR_*_INVERT,
 *                               jesli kreci sie w miejscu - odwroc jeden;
 *   pchniecie recznie do przodu -> cnt_l i cnt_r w tele/drive rosna,
 *                               jesli ktores maleje - odwroc jego ENC_*_INVERT;
 *   kreci sie tylko lewe kolo -> zmienia sie cnt_l, nie cnt_r. */
#define FLORA_MOTOR_L_INVERT true
#define FLORA_MOTOR_R_INVERT false
#define FLORA_ENC_L_INVERT   true
#define FLORA_ENC_R_INVERT   false

/* ---- I2C (INA226) ---- */
#define FLORA_PIN_I2C_SDA GPIO_NUM_8
#define FLORA_PIN_I2C_SCL GPIO_NUM_9

/* ---- UART do glowicy masztu ---- */
#define FLORA_PIN_HEAD_TX GPIO_NUM_11
#define FLORA_PIN_HEAD_RX GPIO_NUM_12

/* ---- Ultradzwieki RCWL-1655 (wspolny TRIG, echo przez dzielnik) ---- */
#define FLORA_PIN_US_TRIG GPIO_NUM_13
#define FLORA_PIN_US_ECHO_1 GPIO_NUM_14
#define FLORA_PIN_US_ECHO_2 GPIO_NUM_21
#define FLORA_PIN_US_ECHO_3 GPIO_NUM_47

/* ---- Pozostale peryferia ---- */
#define FLORA_PIN_SOIL_ADC GPIO_NUM_1     /**< wilgotnosc gleby, ADC1 kanal 0 */
#define FLORA_PIN_WATER_LEVEL GPIO_NUM_10 /**< XKC-Y25, wyjscie podciagniete do 3,3V */
/** Stan pinu, gdy jest woda. XKC-Y25 NPN zwiera wyjscie do masy (sprawdzone
 *  na robocie 23.12.2026). Odpiety czujnik daje stan wysoki, czyli "brak
 *  wody" - pompka wtedy nie ruszy na sucho. */
#define FLORA_WATER_PRESENT_LEVEL false
#define FLORA_PIN_DS18B20 GPIO_NUM_41     /**< 1-Wire, + 4,7k do 3,3V */
#define FLORA_PIN_MAST_SWITCH GPIO_NUM_39 /**< IRF4905 + NPN, klucz 12V masztu */
#define FLORA_PIN_BOOT GPIO_NUM_0          /**< przycisk BOOT na plytce, tylko odczyt (hub_button.h) */
#define FLORA_PIN_PUMP GPIO_NUM_40        /**< D4184, pompka perystaltyczna */
/** Klucz 12 V sterownika MDD10A (osobny modul mocy, D-022): J4 pin 5,
 *  pull-down 10k na PCB. Obslugiwany tylko przy mdd_key_en = 1 (hub_power). */
#define FLORA_PIN_MDD_SWITCH GPIO_NUM_42

/* ---- Parametry mechaniczne napedu ----
 * Enkoder daje 11 impulsow na obrot WALU SILNIKA. PCNT w trybie kwadraturowym
 * zlicza 4 zbocza na impuls, wiec na obrot wyjscia przekladni przypada:
 *     11 * 4 * przelozenie
 * Przy 270:1 to 11880 zliczen na obrot kola.
 */
#define FLORA_ENCODER_PPR 11      /**< impulsow na obrot walu silnika */
#define FLORA_ENCODER_QUAD_MULT 4 /**< dekodowanie x4 (oba zbocza, oba kanaly) */
#define FLORA_GEAR_RATIO 270.0f /**< potwierdzone przy zakupie silnikow 27.10.2026 */

/**
 * SKUTECZNA srednica kola, nie nominalna.
 *
 * Kola maja nominalnie 130 mm, ale pod ciezarem robota guma sie ugina
 * i promien toczny jest mniejszy.
 *
 * Zmierzone 27.10.2026 na podlodze, trzy przejazdy po 5 s na 40% mocy:
 *   linijka:    427,5 / 432,5 / 430,0 mm   (srednia 430,0, rozrzut 0,6%)
 *   odometria:  452 / 450 mm przy 130 mm   (srednia 450,5)
 *   wspolczynnik 450,5 / 430,0 = 1,048  ->  130 / 1,048 = 124 mm
 *
 * Pierwsza wersja miala 123 mm, policzone z samego pierwszego przejazdu -
 * a ten poszedl lukiem (8,2% roznicy miedzy kolami), wiec linijka mierzyla
 * cieciwe zamiast luku i zanizala droge. Trzy przejazdy razem daja 124 mm.
 *
 * DLACZEGO TUTAJ, A NIE W PRZELOZENIU: oba parametry wchodza do
 * FLORA_MM_PER_COUNT tak samo, wiec matematycznie mozna bylo wpisac
 * 285:1 i zostawic 130 mm. Ale 270:1 to fakt produkcyjny silnika,
 * a promien toczny zalezy od obciazenia i podloza - i to on sie zmieni
 * po wymianie kol albo po zjechaniu na trawe. Poprawka siedzi tam,
 * gdzie lezy jej przyczyna.
 *
 * ================== WARTOSC TYMCZASOWA ==================
 * Zmierzona na PLATFORNIE TESTOWEJ, nie na docelowym robocie. Promien
 * toczny zalezy od obciazenia, a docelowo dojda: bateria LiFePO4 12 Ah,
 * zbiornik 2-3 l wody, maszt z glowica, obudowa ASA. To spory ulamek
 * masy, wiec guma ugnie sie mocniej i srednica bedzie MNIEJSZA niz 124.
 *
 * Dojdzie tez podloze: na trawie kolo zaglebia sie w darn.
 *
 * POWTORZ KALIBRACJE na zmontowanym robocie, na trawie, procedura
 * bringup_drive_calibrate(): kilka przejazdow, pomiar linijka, srednia.
 *
 * SUBTELNOSC, O KTOREJ WARTO PAMIETAC: zbiornik oprozniasz sie w trakcie
 * pracy, wiec masa robota maleje o 2-3 kg i skuteczna srednica rosnie
 * w ciagu dnia. Odometria bedzie przez to dryfowac niezaleznie od
 * jakosci kalibracji - to jeden z powodow, dla ktorych korekta pozycji
 * znacznikami AprilTag nie jest dodatkiem, tylko koniecznoscia.
 * ========================================================
 */
#define FLORA_WHEEL_DIAMETER_MM 124.0f

/**
 * Rozstaw kol (od srodka do srodka styku z podlozem), do odometrii i EKF.
 *
 * WARTOSC TYMCZASOWA: platforma testowa ma ~38-40 cm. Efektywny rozstaw
 * (z poslizgiem i szerokoscia opony 55 mm) wyznaczyc obrotem o 90 st
 * w tescie UMBmark i wpisac tutaj.
 */
#define FLORA_TRACK_MM 390.0f

/* ---- Nawigacja (EKF pozycji w bryle, hub_nav) ----
 * Polozenie poziomej kamery znacznikow w ukladzie robota (+X przod, +Y lewo,
 * od srodka osi kol). TYMCZASOWO os masztu na docelowym korpusie (D-033);
 * na platformie testowej zmierzyc.
 */
#define FLORA_NAV_CAM_X_MM 295.0f
#define FLORA_NAV_CAM_Y_MM 0.0f
/** Obrot osi kamery wzgledem przodu robota [st], dodatni W PRAWO (jak kat
 *  znacznika). Znacznik na osi robota widziany pod katem -a daje cam_yaw = +a.
 *  Kalibracja: znacznik na tasmie od srodka przodu, kat z logu ze zmienionym
 *  znakiem do cmd/config/cam_yaw_deg. */
#define FLORA_NAV_CAM_YAW_DEG 0.0f
/** Wysokosc obiektywu kamery znacznikow i srodka znacznikow nad ziemia [mm].
 *  Kamera podaje odleglosc w linii prostej, EKF liczy na plaszczyznie - przy
 *  roznicy wysokosci dh bryla bierze sqrt(d^2 - dh^2). Oba 0 = bez poprawki.
 *  22.11.2026: kamera 830, znacznik testowy 400 (1,5 m: blad ok. 6 cm). */
#define FLORA_NAV_CAM_H_MM 0.0f
#define FLORA_NAV_TAG_H_MM 0.0f
/** Startowa wariancja drogi kola na mm drogi [mm^2/mm]; z UMBmark i jazd po trawie. */
#define FLORA_NAV_K_WHEEL 0.5f

/* Miejsce pracy - do kompasu slonecznego (pozycja slonca z daty i godziny).
 * Wspolrzedne ogrodu (te same co w bilansie PVGIS). Deklinacja magnetyczna
 * (wschodnia dodatnia) z modelu WMM2025 dla tych wspolrzednych na XII 2026 -
 * IV 2027: +6,15...+6,19 st. */
#define FLORA_SITE_LAT_DEG 50.04
#define FLORA_SITE_LON_DEG 18.79
#define FLORA_MAG_DECLINATION_DEG 6.2f

#define FLORA_COUNTS_PER_WHEEL_REV \
    (FLORA_ENCODER_PPR * FLORA_ENCODER_QUAD_MULT * FLORA_GEAR_RATIO)

/** Droga w mm na jedno zliczenie enkodera. */
#define FLORA_MM_PER_COUNT \
    ((3.14159265f * FLORA_WHEEL_DIAMETER_MM) / FLORA_COUNTS_PER_WHEEL_REV)

/* ---- Kalibracja czujnika wilgotnosci gleby ----
 * Zmierzone 2026-10-15 na egzemplarzu zamontowanym w robocie.
 * Czujnik pojemnosciowy: sucho daje WYZSZY odczyt niz mokro.
 *
 * Uwaga przy interpretacji: punkt "mokro" zdjety w czystej wodzie oznacza
 * pelne zanurzenie, czego gleba nigdy nie osiaga. W ziemi odczyty beda
 * siegac realnie 60-80%, i to jest poprawne - to skala wzgledna, a nie
 * objetosciowa zawartosc wody.
 */
#define FLORA_SOIL_RAW_DRY 3340 /**< w powietrzu */
#define FLORA_SOIL_RAW_WET 1125 /**< zanurzony w wodzie (zmierzone 1120-1130) */

/* ---- Klucze w NVS ----
 * Nazwy sa po angielsku, jak reszta identyfikatorow, i trzymane obok
 * wartosci domyslnych - bo to wlasnie ta para musi sie zgadzac. Stale
 * zamiast literalow, zeby literowka nie przechodzila po cichu jako
 * "klucza nie ma, biore domyslna".
 *
 * Limit NVS to 15 znakow na klucz i na nazwe przestrzeni.
 */
#define FLORA_NVS_NS_CALIB "calib"
#define FLORA_NVS_SOIL_DRY "soil_dry"
#define FLORA_NVS_SOIL_WET "soil_wet"
#define FLORA_NVS_GEAR_RATIO "gear_ratio"
#define FLORA_NVS_ENC_SWAPPED "enc_swapped"
#define FLORA_NVS_MOTOR_L_INV "motor_l_inv"
#define FLORA_NVS_MOTOR_R_INV "motor_r_inv"
#define FLORA_NVS_ENC_L_INV "enc_l_inv"
#define FLORA_NVS_ENC_R_INV "enc_r_inv"
#define FLORA_NVS_GYRO_BIAS_X "gyro_bias_x"
#define FLORA_NVS_GYRO_BIAS_Y "gyro_bias_y"
#define FLORA_NVS_GYRO_BIAS_Z "gyro_bias_z"
#define FLORA_NVS_PUMP_ML_S "pump_ml_s"       /**< wydajnosc pompki [ml/s], hub_sensorcal */
#define FLORA_NVS_INA_SHUNT "ina_shunt"       /**< bocznik INA226 [mOhm] po kalibracji */

/* ---- Parametry nawigacji (hub_params) ----
 * W FLORA_NVS_NS_CALIB, ustawiane przez cmd/config/<klucz> albo przez
 * kalibracje cmd/track_cal i cmd/wheel_cal. Brak klucza = stala
 * wkompilowana wyzej (FLORA_TRACK_MM itd.). Mapa palikow to blob. */
#define FLORA_NVS_TRACK_MM    "track_mm"     /**< efektywny rozstaw kol [mm] */
#define FLORA_NVS_WHEEL_MM    "wheel_mm"     /**< srednia skuteczna srednica kol [mm] */
#define FLORA_NVS_WHEEL_RATIO "wheel_ratio"  /**< srednica prawego / lewego */
#define FLORA_NVS_CAM_X_MM    "cam_x_mm"
#define FLORA_NVS_CAM_Y_MM    "cam_y_mm"
#define FLORA_NVS_CAM_YAW     "cam_yaw_deg"
#define FLORA_NVS_CAM_H       "cam_h_mm"
#define FLORA_NVS_TAG_H       "tag_h_mm"
#define FLORA_NVS_SITE_LAT    "site_lat"
#define FLORA_NVS_SITE_LON    "site_lon"
#define FLORA_NVS_MAG_DECL    "mag_decl"
#define FLORA_NVS_TAG_MAP     "tag_map"
#define FLORA_NVS_NAV_POSE    "nav_pose"     /**< ostatnia poza na postoju (hub_nav) */

/* ---- Regulator predkosci kol (hub_drive) ----
 * Klucze w FLORA_NVS_NS_CALIB, ustawiane przez cmd/config/<klucz>.
 * Domyslne celowo "puste": strojenie zaczyna sie od zera, kolejnosc
 * w hub/main/hub_drive.h. Jednostki: moc w %, predkosc w mm/s.
 *
 * Punkt zaczepienia dla kff: 27.10.2026 na 40% mocy robot jechal
 * ~86 mm/s (430 mm w 5 s), czyli kff rzedu 0,3-0,4 po odjeciu ks.
 */
#define FLORA_NVS_PID_KP     "pid_kp"
#define FLORA_NVS_PID_KI     "pid_ki"
#define FLORA_NVS_PID_KD     "pid_kd"
#define FLORA_NVS_PID_KFF    "pid_kff"
#define FLORA_NVS_PID_KS     "pid_ks"
#define FLORA_NVS_PID_ACC    "pid_acc"
#define FLORA_NVS_PID_VMAX   "pid_vmax"
#define FLORA_NVS_DRIVE_MODE "drive_mode"

#define FLORA_PID_KP_DEFAULT    0.1f
#define FLORA_PID_KI_DEFAULT    0.0f
#define FLORA_PID_KD_DEFAULT    0.0f
#define FLORA_PID_KFF_DEFAULT   0.0f
#define FLORA_PID_KS_DEFAULT    0.0f
#define FLORA_PID_ACC_DEFAULT   300.0f  /**< mm/s^2; 0 = bez rampy */
#define FLORA_PID_VMAX_DEFAULT  150.0f  /**< mm/s przy suwaku mocy 100% */
/** Twardy limit predkosci jazdy w trybie pid (wymaganie NF-06, 0,15 m/s).
 *  Ograniczaja go zakresy pid_vmax i p_vmax w zdalnej konfiguracji
 *  i odczyt nastawy z NVS - wiekszej wartosci nie da sie ustawic. */
#define FLORA_DRIVE_VMAX_LIMIT  150.0f

/* ---- Siec: WiFi i MQTT ----
 * ================== DO UZUPELNIENIA ==================
 * Na razie wpisane na sztywno. Sluza jako wartosci DOMYSLNE - aplikacja
 * czyta je z NVS, wiec po pierwszym zapisaniu zmiana nie wymaga juz
 * rekompilacji. Tym samym wzorcem co kalibracja gleby.
 *
 * Uwaga: te stale trafiaja do binarki jawnym tekstem. Przed oddaniem
 * repozytorium na zewnatrz przenies je do NVS i wyczysc stad.
 * =====================================================
 */
#define FLORA_WIFI_SSID_DEFAULT "iPhone Robert"
#define FLORA_WIFI_PASS_DEFAULT "SWER1234"
/* Broker docelowy: serwer (tools/server), MQTT z TLS i logowaniem.
 * LOGINU I HASLA TU NIE MA: kazdy robot ma wlasne, w partycji "fctry"
 * (flora_id.h), zeby nie trafialy do repo ani do binarek OTA. */
#define FLORA_MQTT_URI_DEFAULT "mqtts://vps-91a4a09b.vps.ovh.ca:8883"
/* Numer seryjny (login i temat flora/<numer>) dla plytek bez partycji "fctry"
 * z danymi z produkcji - patrz flora_id.h. */
#define FLORA_SERIAL_DEFAULT "robot1"
/* Zapas: broker na Macu, bez hasel, po nazwie mDNS (DHCP hotspotu zmienia
 * adresy, nazwa zostaje; `scutil --get LocalHostName`). Robot probuje go,
 * gdy serwer nie odpowiada - w domu bez internetu, albo bez hasla w NVS -
 * i wtedy da sie go naprawic z lokalnego panelu. */
#define FLORA_MQTT_URI_LOCAL "mqtt://Roberts-MacBook-Pro.local:1883"

#define FLORA_NVS_NS_NET "net"
#define FLORA_NVS_WIFI_SSID "wifi_ssid"
#define FLORA_NVS_WIFI_PASS "wifi_pass"
/* Ostatnia siec, ktora doprowadzila do brokera (flora_net.c). Zapisuje ja sam
 * robot; po zmianie WiFi na zle dane wraca wlasnie do niej. */
#define FLORA_NVS_WIFI_PREV_SSID "wifi_prev_ssid"
#define FLORA_NVS_WIFI_PREV_PASS "wifi_prev_pass"
#define FLORA_NVS_MQTT_URI "mqtt_uri"
/* Login i haslo brokera ustawione zdalnie; bez wpisu obowiazuja dane
 * z produkcji (flora_id_login). Ustawiane zdalnie: cmd/config/mqtt_user, mqtt_pass. */
#define FLORA_NVS_MQTT_USER "mqtt_user"
#define FLORA_NVS_MQTT_PASS "mqtt_pass"
#define FLORA_NVS_LOGIN_OWNER "login_owner" /**< numer seryjny, do ktorego nalezy powyzszy login */
#define FLORA_NVS_BLE_PASS "ble_pass" /**< kod parowania Bluetooth zamiast tego z produkcji */

/* ---- Autonomia (hub_autocfg): straznik, pilot, podlewanie, misja, sen ----
 * Wszystko domyslnie WYLACZONE; przelaczniki i progi w tej przestrzeni NVS,
 * ustawiane przez cmd/config/<klucz>. Lista kluczy: hub/main/hub_autocfg.h. */
#define FLORA_NVS_NS_AUTO "auto"
#define FLORA_NVS_AUTO_AREA "area"   /**< obszar roboczy, 4 x float (cmd/area) */

/* ---- Diagnostyka ---- */
#define FLORA_NVS_NS_SYS "sys"
#define FLORA_NVS_RESET "reset"           /**< reset przyciskiem do dokonczenia przy starcie */
#define FLORA_NVS_BOOT_COUNT "boot_count" /**< licznik startow, do wykrycia petli restartow */

/* ---- Zasilanie ---- */
#define FLORA_SHUNT_MILLIOHM 10.0f /**< INA226 z rezystorem R010 */
#define FLORA_BATTERY_CELLS 4      /**< LiFePO4 4S, 12,8V nominalnie */
