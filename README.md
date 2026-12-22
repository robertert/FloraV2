# Flora: an autonomous mobile IoT platform for plant care

[![host tests](https://github.com/robertert/FloraV2/actions/workflows/tests.yml/badge.svg)](https://github.com/robertert/FloraV2/actions/workflows/tests.yml)

A solar-powered robotic plant pot that lives outdoors on a home lawn. It moves
to sunnier spots on its own, knows where it is within the garden, avoids
obstacles, monitors the plant and the weather, and waters the plant from an
onboard tank. The owner only sets up the work area once and refills the water
every one to three weeks; everything else, including telemetry, remote control
and firmware updates, goes through a self-hosted IoT backend.

Engineering thesis: *Design and Implementation of an Autonomous Mobile IoT
Platform for Monitoring and Optimizing Plant Growth Conditions*, AGH University
of Krakow, Computer Science and Intelligent Systems, 2026.

<p align="center">
  <img src="docs/img/robot_model.jpg" width="420" alt="CAD model of the robot">
</p>

## At a glance

| | |
|---|---|
| **Robot** | 3D-printed ASA body, 658 x 360 x 275 mm, about 84 cm tall with the mast, under 15 kg with plant and full tank |
| **Compute** | three ESP32-S3 microcontrollers (body, mast head, obstacle camera) |
| **Firmware** | C on ESP-IDF 6.1 and FreeRTOS, about 27k lines, 37 components |
| **Localization** | wheel odometry, gyro-stabilized heading, sun compass and AprilTag landmarks fused in an extended Kalman filter |
| **Vision** | AprilTag detection and camera-based free-space detection, both running on the microcontrollers |
| **Energy** | 20 W solar panel, LiFePO4 12.8 V 12 Ah battery, switchable power domains, deep sleep, no docking station |
| **IoT** | MQTT over TLS, InfluxDB, Grafana, web control panel, OTA updates with rollback, all in Docker on a VPS |
| **Tooling** | Fusion 360, KiCad, Bambu Lab printer, Python prototypes, GitHub Actions CI/CD |

## How it works

A typical day: after waking up, the robot measures light, air temperature,
humidity and pressure, soil moisture and battery state. If the plant has been
in shade for longer than a set time and enough time has passed since the last
move, it looks for a sunnier spot inside the work area. When the soil gets too
dry, it waters the plant in small doses, waiting for the water to soak in
between them. After dark, or when the battery is low, it limits itself to
periodic measurements and deep sleep.

The work area is a rectangle on the lawn marked by posts with AprilTag
markers in its corners. The markers define the map coordinate frame and let
the robot correct the position it estimates from odometry.

## System architecture

```mermaid
flowchart LR
  subgraph Robot
    direction TB
    subgraph Mast head
      HEAD[Head ESP32-S3<br/>ICM-20948 IMU, 4x VEML7700<br/>sun compass, BME280,<br/>68° camera: AprilTags]
      OBS[Obstacle camera ESP32-S3<br/>160° camera facing down<br/>free-space detection]
    end
    BODY[Body ESP32-S3<br/>drive and encoders, sonars,<br/>soil, water level, pump,<br/>power measurement,<br/>position EKF, decisions]
    OBS -- UART --> HEAD
    HEAD -- "UART (one cable inside the mast)" --> BODY
  end
  BODY -- WiFi, MQTT/TLS --> SRV[(Server, Docker<br/>Mosquitto, Telegraf,<br/>InfluxDB, Grafana,<br/>web panel, OTA files)]
  USER[Browser] --> SRV
```

The functions are split across three microcontrollers because of physical
constraints:

1. **Heading sensors on the mast.** The magnetometer has to be away from the
   motors and drive currents, so the IMU sits at the top of a carbon-fiber
   mast (a steel tube would disturb the field).
2. **Sun compass on top.** It needs an unobstructed view of the sky.
3. **Two cameras, two processors.** Marker detection and obstacle detection
   need different lenses, pixel formats and a lot of CPU each, and the
   ESP32-S3 has a single camera interface.
4. **Position estimation and decisions in the body.** The encoders and the
   motor driver are wired there, so the speed loop and the pose filter use
   encoder data without link latency, drive protections keep working if the
   mast link fails, and the mast can be powered off to save energy without
   losing the robot's position.

Units exchange raw measurements with their uncertainty rather than finished
results: the camera sends range and bearing to each marker, the head sends a
heading with its standard deviation, and the filter in the body weighs them.

## Key design decisions

| Decision | Rejected alternatives | Rationale |
|---|---|---|
| Solar power only, no docking station; user refills water | docking station with charging and water refill | no garden infrastructure and no return-to-base navigation; the robot's energy use is small compared with the panel's yield |
| LiFePO4 battery | Li-ion, AGM | better thermal safety than Li-ion in a sun-heated enclosure, many cycles, lighter than AGM |
| Differential drive with two casters, turning in place | four-wheel drive, tracks, arc turns | simplest kinematics; at low speed off-road drives do not pay for their weight and power; turning in place gives a predictable path near obstacles and the area boundary |
| Odometry + inertial sensors + sun compass + AprilTags on posts | RTK GNSS, perimeter wire | low cost, no base station, nothing to bury; a few markers are enough to correct drift in a small area |
| Work area as a rectangle in a frame defined by the posts, no map | SLAM | a small predefined area does not need mapping; known marker positions simplify estimation and verification |
| Sensors and marker camera on a removable mast | sensors in the body | magnetometer away from the drive, open sky view, camera sees markers above the grass and the plant, mast removable for transport |
| Downward camera plus ultrasonic rangers for obstacles | rangers only, LiDAR | rangers have a dead zone and a narrow field of view; LiDAR is expensive and power-hungry |
| Self-hosted server with MQTT | commercial IoT cloud, HTTP | lightweight publish/subscribe for constrained devices, full control of the data, no fees or limits, open-source data stack |

## Mechanical design

The body is printed in UV-resistant ASA on a 256 x 256 mm printer bed, so it
is split into modules that are solvent-welded and bolted together; the walls
are the load-bearing structure (no metal frame) to stay within the 15 kg
budget. The body has three zones along its length: the pot sits low in a
recess above one caster, which lowers the center of mass; a sealed tub holds
the removable 3 l water tank in the middle, with a drain to the lawn so a leak
never reaches the inside; the battery, electronics and the mast socket are at
the front, next to the cameras and rangers. Water and electronics are strictly
separated, and the target ingress protection is IP65 (gland seals, EPDM cord
in the lid, a breather membrane).

<p align="center">
  <img src="docs/img/body_zones.jpg" width="440" alt="Body cross-section: pot, water tank, electronics">
  <img src="docs/img/drivetrain_bottom.jpg" width="300" alt="Drivetrain seen from below">
</p>

The drivetrain was sized for driving uphill with acceleration: with an assumed
rolling-resistance coefficient of 0.15 on grass, a 5° design slope needs
about 1.21 N·m per wheel, 39% of stall torque, so the 270:1 gear ratio was
chosen over 394:1 (it reaches the 150 mm/s working speed, and traction, not
torque, limits the climbable slope to about 6°).

The mast is a 20 mm carbon-fiber tube with an anti-rotation lock, because
any rotation of the head relative to the body would look like a heading
change. The head is a sealed cylinder with a transparent acrylic dome over the
sun-compass cross; the marker camera looks forward through a side window,
tilted 7° down, and the obstacle camera looks down through the floor. The
air sensor sits below the head in a Stevenson-screen style shelter.

<p align="center">
  <img src="docs/img/mast.jpg" width="150" alt="Mast with head and sensor shelter">
  <img src="docs/img/head_section.jpg" width="320" alt="Head cross-section">
  <img src="docs/img/sun_compass_top.jpg" width="240" alt="Sun compass cross with four light sensors">
</p>

## Power system

```mermaid
flowchart LR
  PV[Solar panel 20 W] --> CHG[CN3722 charger<br/>constant-voltage MPPT]
  CHG --> BAT[LiFePO4 12.8 V 12 Ah<br/>with BMS]
  BAT --> SW[Main switch, fuse] --> INA[INA226<br/>voltage and current] --> BUS[+12 V bus]
  BUS --> MP[MP1584 5 V<br/>body ESP32 and sensors]
  BUS --> K1[High-side switch] --> XL[XL4015 5 V<br/>mast: head and camera]
  BUS --> K2[High-side switch] --> MDD[MDD10A motor driver<br/>2x JGB37-520]
  BUS --> PUMP[Peristaltic pump<br/>low-side MOSFET]
```

Loads that do not need to run all the time are switched off: the mast
(including its converter) and the motor driver, which alone would draw about
15 Wh per day at idle. The switches are high-side P-MOSFETs driven through an
NPN transistor, with resistors that keep every actuator off while the
microcontroller resets; switching the positive rail rather than ground avoids
powering the mast through the UART lines. Battery state is estimated from
voltage with thresholds placed on the steep parts of the LiFePO4 discharge
curve, and the BMS is only a last line of defense.

## Electronics

| Unit | Board | Connected hardware |
|---|---|---|
| **Body** | ESP32-S3-DevKitC-1, 16 MB flash, 8 MB PSRAM | Cytron MDD10A driver and Hall encoders on the hardware pulse counter (11,880 counts per wheel turn), 3x waterproof ultrasonic rangers, INA226, DS18B20 on the battery, capacitive soil moisture sensor, XKC-Y25 non-contact water level, pump driver, two power switches |
| **Head** | Freenove ESP32-S3 WROVER CAM | OV5640 camera 68°, ICM-20948 (accelerometer, gyro, AK09916 magnetometer), BME280, TCA9548A multiplexer with 4x VEML7700 (fixed I2C address), two UARTs |
| **Obstacle camera** | Freenove ESP32-S3 WROVER CAM | OV5640 camera 160° facing down, UART to the head |

Two custom PCBs designed in KiCad replace the breadboard wiring of the test
platform. Motor currents run on a separate mounting plate, not through the
microcontroller board.

<p align="center">
  <img src="docs/img/pcb_body.png" width="400" alt="Body PCB">
  <img src="docs/img/pcb_head.png" width="400" alt="Head PCB">
</p>

## Software architecture

All logic (filters, calibrations, controllers, autonomy decisions, vision) is
written as plain C components with no ESP-IDF dependency and tested on a
computer; the firmware of each unit only connects them to hardware and
FreeRTOS tasks. The same filter code runs on the robot, in unit tests and in
a replay tool that re-runs recorded drives on a laptop.

| Area | Components (`components/`) |
|---|---|
| Position estimation | `flora_nav`: extended Kalman filter, navigation core running several sensor-combination variants in parallel, sun ephemeris, sun-compass gating, log replay |
| Heading | `flora_heading`: Kalman filter of heading and gyro bias, 3D magnetometer calibration, magnetic disturbance detection |
| Vision | `flora_tags` (AprilTag 36h11), `flora_ground` (free-space detection), `flora_camera` |
| Motion control | `flora_pid` (PI with feed-forward and static friction), `flora_pilot` (go-to-point, landmark scan), `flora_motors`, `flora_encoders` |
| Decision layer | `flora_guard`, `flora_water`, `flora_seek`, `flora_mission`, `flora_energy` |
| Communication | `flora_link` (framed UART with CRC, ACK and retries), `flora_msgs` (versioned message contract), `flora_mqtt`, `flora_net`, `flora_ota`, `flora_diag` |
| Drivers | `flora_icm20948`, `flora_veml7700`, `flora_bme280`, `flora_ina226`, `flora_i2cmux`, `flora_sonar`, `flora_soil`, `flora_level`, `flora_temp`, `flora_pump`, `flora_pwrsw`, `flora_store` |

### Main subsystems

- **Inter-unit link.** A framed binary protocol over UART with CRC, sequence
  numbers and acknowledged, retried commands; a versioned message contract
  shared by all three units with compile-time size checks; the head relays
  the obstacle camera's frames, since a single cable runs down the mast.
- **Drive control.** A 50 Hz per-wheel speed loop (PI, feed-forward and a
  static-friction term) with an acceleration ramp; stall detection from
  encoders and bus current; a hold timer on every speed command so a stuck
  task cannot leave the robot driving.
- **Heading.** A Kalman filter on the head fuses the gyro with the
  magnetometer and estimates gyro bias, with zero-velocity updates while the
  robot stands still. The magnetometer calibration is 3D (hard and soft iron)
  and uses the site's magnetic inclination; a disturbance detector drops the
  magnetometer near steel. A heading that started without a magnetometer
  stays relative and cannot be overwritten by it.
- **Position.** A 4-state EKF `[x, y, theta, b]`, where `b` is the compass
  heading of the map's X axis. Odometry drives the prediction; heading, sun
  compass and AprilTag range and bearing are gated updates. A heading jump not
  seen by the gyro shifts only the reference `b`, never the robot's pose.
  Several variants with different sensor sets run side by side for
  comparison, and the pose survives restarts.
- **Vision.** The head converts frames to grayscale, corrects the mirrored
  sensor and detects AprilTags at full 320x240 resolution, with camera
  mounting (yaw, height above the tags) compensated at runtime. The obstacle
  camera learns what the ground looks like near the robot in every frame and
  finds where that stops, on a polar grid, comparing chromaticity so shadows
  are not obstacles; the result is the distance to the nearest obstacle in
  16 sectors.
- **Decision layer.** A drive guard (directional obstacle veto, tilt,
  voltage, stale data), a go-to-point pilot, sun seeking that escapes shade
  by probing points away from the sun inside the work area, watering with
  hysteresis, dosing, soak time, daily limits and failure detection, and
  energy modes with deep sleep. Each behavior has its own runtime switch and
  is off by default.
- **Safety.** Every motor command goes through one choke point that asks the
  guard every cycle; a stale verdict means no permission. Speed is capped at
  0.15 m/s; after a controller reset the motors and the pump stay off.

### IoT platform

- **Telemetry and control.** Every sensor reading, filter state and log
  warning is published over MQTT with TLS and authentication; commands are
  acknowledged; parameters and calibrations live in NVS and can be changed
  remotely without reflashing.
- **Offline buffering.** Without a broker connection, environment
  measurements go to a power-loss-safe ring log in a dedicated flash
  partition (CRC, write-last commit markers) and are replayed later with
  their original timestamps, so the time series have no gaps.
- **Backend.** Caddy (HTTPS), Mosquitto, Telegraf, InfluxDB and Grafana in
  Docker on a VPS, deployed by GitHub Actions from version tags with a health
  check and automatic rollback.
- **Web panel.** Live telemetry, manual driving with a dead-man switch,
  calibrations, settings and a live map with the robot's pose, uncertainty,
  filter variant trails, landmarks and click-to-go.
- **Over-the-air updates.** A git tag makes CI build the firmware and publish
  it to the server; the robot downloads it over HTTPS, checks its SHA-256,
  boots on probation and rolls back automatically if it cannot reach the
  broker.

## Methodology

The project was built incrementally: component bring-up on a breadboard, a
test platform integrating drive, power and sensors, custom PCBs and the mast
integrating all three units, indoor tests on a marked grid, and finally the
target enclosure and outdoor tests. The software logic was developed and
checked on a computer in parallel, before it reached the hardware.

- **Host tests** for every algorithm component run with AddressSanitizer and
  UBSan on each push (`sh tools/host_tests.sh`).
- **Parity tests** check the C vision code against its Python prototype on
  recorded frames.
- **Recording and replay** of drives lets the position filter be re-run and
  tuned on a laptop without driving the robot.

## Repository layout

```
hub/            body firmware (ESP-IDF application)
node/           mast head firmware
tagcam/         obstacle camera firmware
components/     shared components: pure C algorithms and drivers
ui/             web control panel (Vite + React), iPhone app (Expo) and shared TS core
tools/
  dashboard/    local Mosquitto config for the Mac broker
  server/       Docker backend and deployment
  telemetry/    Telegraf and Grafana configuration, data export
  rec/          drive recording and plotting
  vision/       Python vision prototypes and data collection
  host_tests.sh host test runner
schemat/        KiCad schematics and PCBs
docs/           architecture, guides, test journal, roadmap (Polish), figures
.github/        CI: host tests, firmware builds, server deployment
```

Directory names `hub` and `node` come from an earlier version of the
project: `hub` is the body unit, `node` is the mast head.

## Building

Requires ESP-IDF v6.1. The helper script sets up the environment and finds
the serial port:

```sh
./dev.sh hub build            # body firmware
./dev.sh node fm              # build, flash and monitor the mast head
./dev.sh tagcam fm            # obstacle camera
sh tools/host_tests.sh        # host tests with sanitizers
./dev.sh help                 # all commands
```

## Documentation

Detailed documentation is in Polish, indexed in [`docs/`](docs/README.md):

| Document | Contents |
|---|---|
| [`docs/ARCHITEKTURA.md`](docs/ARCHITEKTURA.md) | complete system architecture: hardware, protocols, algorithms, decision layer, backend, design decisions |
| [`docs/PRZEWODNIK.md`](docs/PRZEWODNIK.md) | working with the project: MQTT debugging, OTA, camera preview, tools |
| [`docs/TESTY_RECZNE.md`](docs/TESTY_RECZNE.md) | hardware bring-up and calibration checklists |
| [`docs/CZESTE_BLEDY.md`](docs/CZESTE_BLEDY.md) | troubleshooting: symptoms, causes, checks |
| [`docs/TODO.md`](docs/TODO.md) | roadmap |

## Status

The system runs on the test platform: all three units, localization with
AprilTags, the speed loop and go-to-point navigation, obstacle detection,
telemetry, OTA and the backend. In progress: the target enclosure, bring-up
on grass with landmark posts, and enabling the autonomous behaviors one by
one.

## Author

Robert Jacak, AGH University of Krakow.
