# Flora: developer documentation

Detailed design notes and build instructions. For a short overview with test
results see the main [`README.md`](../README.md).

Engineering thesis, AGH University of Krakow, 2026.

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

## Key design decisions

| Decision | Rejected alternatives | Rationale |
|---|---|---|
| Solar power only, no docking station; user refills water | docking station with charging and water refill | no garden infrastructure and no return-to-base navigation; the robot's energy use is small compared with the panel's yield |
| LiFePO4 battery | Li-ion, AGM | better thermal safety than Li-ion in a sun-heated enclosure, many cycles, lighter than AGM |
| Differential drive with two casters, turning in place | four-wheel drive, tracks, arc turns | simplest kinematics; at low speed off-road drives do not pay for their weight and power; turning in place gives a predictable path near obstacles and the area boundary |
| Odometry + inertial sensors + AprilTags on posts | RTK GNSS, perimeter wire | low cost, no base station, nothing to bury; a few markers are enough to correct drift in a small area |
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
separated, and the design target is IP65 (gland seals, EPDM cord
in the lid, a breather membrane). The built enclosure does not meet it: the
printed parts warped slightly at the joints.

<p align="center">
  <img src="img/body_zones.jpg" width="440" alt="Body cross-section: pot, water tank, electronics">
  <img src="img/drivetrain_bottom.jpg" width="300" alt="Drivetrain seen from below">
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
  <img src="img/mast.jpg" width="150" alt="Mast with head and sensor shelter">
  <img src="img/head_section.jpg" width="320" alt="Head cross-section">
  <img src="img/sun_compass_top.jpg" width="240" alt="Sun compass cross with four light sensors">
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
  <img src="img/pcb_body.png" width="400" alt="Body PCB">
  <img src="img/pcb_head.png" width="400" alt="Head PCB">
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

- **Inter-unit link.** Framed UART protocol with CRC, sequence numbers and
  acknowledged commands. All units share one versioned message contract, and the
  head relays the obstacle camera's frames because only one cable runs down the mast.
- **Drive control.** 50 Hz speed loop per wheel: PI, feed-forward, static friction
  and an acceleration ramp. Stalls are detected from the encoders and bus current.
- **Heading.** A Kalman filter fuses the gyro and magnetometer and estimates gyro
  bias, with zero-velocity updates at standstill. A detector drops the magnetometer
  near steel.
- **Position.** EKF with state `[x, y, theta, b]`, where `b` is the compass heading
  of the map's X axis. Distance comes from the wheels and rotation from the gyro.
  Head heading and AprilTags are gated updates. The sun compass is used only in the
  comparison variants, because it turned out to be too inaccurate for heading.
- **Vision.** AprilTags are detected at 320x240, obstacles on a polar grid of
  16 sectors by comparing the color of the ground near the robot with the rest.
- **Decision layer.** Drive guard, go-to-point pilot with detours, sun seeking,
  watering in doses, and energy modes with deep sleep. Each has its own runtime
  switch and is off by default.

### IoT platform

- **Backend:** Caddy, Mosquitto, Telegraf, InfluxDB and Grafana in Docker on a VPS,
  deployed by GitHub Actions from version tags, with a health check and rollback.
- **Offline buffer:** measurements go to a ring log in flash and are sent later with
  their original timestamps.
- **Updates:** a git tag makes CI build and publish the firmware. The robot verifies
  SHA-256, boots on probation and rolls back if it cannot reach the broker.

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

## More

Protocols, algorithms and the command list are in
[`ARCHITEKTURA.md`](ARCHITEKTURA.md), in Polish. All documents:
[`README.md`](README.md).
