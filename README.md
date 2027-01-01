# FloraV2: autonomous solar-powered plant robot

[![host tests](https://github.com/robertert/FloraV2/actions/workflows/tests.yml/badge.svg)](https://github.com/robertert/FloraV2/actions/workflows/tests.yml)

A mobile plant pot that knows where it is, drives its plant out of the shade,
avoids obstacles and waters the plant, all on three ESP32-S3 microcontrollers.
My individual engineering thesis at AGH University of Krakow: mechanics, PCBs,
firmware, localization, vision and backend.

<p align="center">
  <img src="docs/img/robot_front.jpg" width="32%" alt="Front view, with an AprilTag landmark on the wall">
  <img src="docs/img/robot_side.jpg" width="32%" alt="Side view: solar panel, plant, sensor mast">
  <img src="docs/img/robot_top.jpg" width="32%" alt="Top view: light sensors under the dome, solar panel, plant">
</p>

## Highlights

- **44 mm position error after 14.4 m with AprilTag landmarks**, where wheel odometry alone was off by 1.1 m
- **20 of 20** go-to-point drives completed, **10 of 10** obstacle stops without contact
- **3 of 3** broken firmware updates rolled back by the robot itself
- **0 records lost** in a 2 h 38 min WiFi outage followed by a power loss
- **C firmware on ESP-IDF and FreeRTOS**, algorithms tested in CI with ASan and UBSan
- **2 custom PCBs** and an 11.4 kg 3D-printed robot with a 20 W solar panel

Measured on the finished robot, indoors, with a tape measure as ground truth.
Outdoor testing is the next step, see [status](#status-and-roadmap).

## Architecture

```mermaid
flowchart TB
  subgraph CAM["Obstacle camera, ESP32-S3"]
    C1["obstacle task, 4 Hz<br/>OV5640, 160° facing down"]
  end
  subgraph HEAD["Mast head, ESP32-S3"]
    H1["fusion task, 60 Hz<br/>ICM-20948 over I2C"]
    H2["AprilTag task, own core<br/>OV5640, 68°"]
    H3["slow sensors over I2C<br/>BME280, 4x VEML7700 behind a mux"]
  end
  subgraph BODY["Body, ESP32-S3"]
    B1["nav task, 50 Hz<br/>position EKF, encoders on PCNT"]
    B2["safety task, 20 Hz<br/>camera, sonars, tilt, voltage"]
    B3["pilot and mission tasks"]
    B4["wheel speed loop, 50 Hz<br/>2 DC motors"]
    B5["telemetry task<br/>INA226, soil, water, flash buffer"]
    B1 --> B3 --> B4
    B2 -- "permission" --> B4
  end
  SRV["Server in Docker<br/>Mosquitto, Telegraf, InfluxDB, Grafana, OTA"]
  APP["Web panel, iPhone app"]
  CAM -- "UART" --> HEAD
  HEAD -- "UART, CRC-16, ACK" --> BODY
  BODY <-- "MQTT over TLS" --> SRV
  SRV <--> APP
```

**Why three microcontrollers?** The magnetometer must be far from the motors, so
the IMU sits on the mast. The cameras need different lenses and pixel formats, and
the ESP32-S3 has one camera interface. Motor control stays in the body, next to the
encoders, so the robot stops safely even if the mast link fails.

## What I built

| Module | What it does | Interface |
|---|---|---|
| [`flora_icm20948`](components/flora_icm20948), [`flora_bme280`](components/flora_bme280), [`flora_veml7700`](components/flora_veml7700), [`flora_ina226`](components/flora_ina226) | sensor drivers written at register level | I2C |
| [`flora_link`](components/flora_link), [`flora_msgs`](components/flora_msgs) | framed protocol: CRC-16, acknowledged commands, retries, resync after errors, versioned messages | UART |
| [`flora_nav`](components/flora_nav) | 4-state extended Kalman filter, several sensor sets in parallel, drive replay | plain C |
| [`flora_heading`](components/flora_heading) | heading and gyro bias filter, 3D magnetometer calibration | plain C |
| [`flora_ground`](components/flora_ground) | obstacle detection from a camera image | plain C |
| [`flora_pid`](components/flora_pid), [`flora_encoders`](components/flora_encoders) | wheel speed control with feed-forward | PWM, PCNT |
| [`flora_guard`](components/flora_guard), [`hub_safety.c`](hub/main/hub_safety.c) | permission for every movement | FreeRTOS |
| [`flora_pilot`](components/flora_pilot), [`flora_seek`](components/flora_seek), [`flora_water`](components/flora_water) | go-to-point with detours, sun seeking, watering | plain C |
| [`flora_ota`](components/flora_ota), [`flora_spool`](components/flora_spool) | updates with rollback, power-loss-safe flash log | HTTPS, flash |
| [`ui/`](ui), [`tools/server/`](tools/server) | React panel, iPhone app, backend deployment | MQTT |

**Not mine:** ESP-IDF and FreeRTOS, the `esp32-camera` driver, the AprilTag
detector, the DS18B20 driver and the MQTT client. For AprilTag I wrote the
integration: camera mounting correction, timing and use in the filter.

## Engineering decisions

### 1. Fuse sensors, because each one fails differently

<p align="center">
  <img src="docs/img/localization.png" width="850" alt="The same 14.4 m drive estimated with three sensor sets: 1109 mm, 395 mm and 44 mm end error">
</p>

These are three estimates of the same drive. Wheels slip when the robot turns in
place. The magnetometer was wrong by 10 to 20° indoors. The final filter takes
distance from the wheels and rotation from the gyro, and corrects both with
AprilTags at known positions.

During one test the heading jumped by 154° while the robot stood still, because
the head had realigned to a disturbed magnetometer. The filter now keeps the
compass direction of the map as a separate state. A jump that the gyro did not see
moves that state and not the robot.

### 2. Learn the ground, not the obstacles

<img src="docs/img/obstacle_grid.jpg" width="260" align="right" alt="Detector output: polar grid over the camera image, blocked cells in red">

In every frame the camera learns what the ground looks like near the robot, then
looks for where that ends, in 16 directions. It compares color, not brightness, so
shadows are not obstacles. There is no training data and no neural network.

The C code gave the same result as my Python prototype on 66 of 66 recorded frames.
It still crashed on the ESP32 after two seconds: 9 kB of histograms on a 4 kB task
stack, which a laptop never notices. The buffers are now allocated outside the stack.

<br clear="right">

### 3. Turn the camera preview off

An open HTTP preview competed with the vision task for frames, and the time per
frame rose from **233 ms to 1728 ms**. The preview is now a service option, off by
default. Without networking, the linker also drops the whole network stack, and that
firmware image shrank from **1034 kB to 398 kB**.

### 4. Change the goal when the data says so

Four light sensors were meant to work as a sun compass with 15° accuracy. In full
sun the error reached 29°, because usually only one sensor sees the sun directly. I
removed it from the position estimate and kept what the data supports: which side the
sun is on, and whether the robot is in sun or shade.

## Reliability and testing

I treated faults as something to detect, isolate and recover from, the idea known in
space systems as FDIR:

| Fault | Detection | Reaction | Tested |
|---|---|---|---|
| Mast link lost | no data for about 0.6 s | motors stop | 3 of 3 |
| Blocked wheel | encoder or motor current | both motors off, fault latched | 3 of 3 |
| Robot tilted | IMU above 20° | motors stop | 3 of 3 |
| Broken firmware | crash, or no server within 300 s | rollback to the previous version | 3 of 3 |
| Network or power loss | no broker connection | data kept in flash, sent later with original time | no loss |
| Unexpected reset | reset reason read at boot | reported in telemetry, actuators stay off | 6 manual resets |

**Telemetry and commands (TM/TC).** Telemetry between the units is sent without
acknowledgement, because the next frame replaces a lost one. Commands are
acknowledged and retried, so they are always absolute ("set rate to 20") and safe to
repeat.

**Host tests.** The algorithms have no ESP-IDF dependency. They run on a computer
with AddressSanitizer and UBSan on every push that changes them.

**Replay.** Drives are recorded at the filter rate and replayed through the same C
code that runs on the robot. On one recording, this helped me cut the error at a
checkpoint from 210 to 91 mm without driving again.

**Simulation.** The real mission code runs in 500 random gardens. It ends with the
robot in the sun in 93% of them. The first version reached about 86%: it stopped when
the mast was in the sun and the plant was still in shade.

## Hardware

<p align="center">
  <img src="docs/img/pcb_body.png" width="46%" alt="Body PCB, KiCad render">
  <img src="docs/img/pcb_head.png" width="46%" alt="Mast head PCB, KiCad render">
</p>

Schematics: [body (PDF)](schemat/schemat.pdf), [mast head (PDF)](schemat/maszt_schemat/maszt_schemat.pdf).
KiCad sources and Gerbers are in [`schemat/`](schemat).

| | |
|---|---|
| **Power** | 20 W panel, CN3722 MPPT charger, LiFePO4 12.8 V 12 Ah, switched 12 V domains, under 10 mA in sleep |
| **Drive** | 2x JGB37-520 geared motors with Hall encoders, Cytron MDD10A driver |
| **Sensing** | 2x OV5640, ICM-20948, 4x VEML7700, BME280, INA226, DS18B20, 3x ultrasonic, soil moisture, water level |
| **Body** | ASA prints, 658 x 360 x 275 mm, walls carry the load; removable carbon-fiber mast |

Pull-down resistors keep the motors and the pump off while the microcontroller
resets. That protection does not depend on firmware.

<p align="center">
  <img src="docs/img/test_platform.jpg" width="19%" alt="First test platform with breadboard wiring">
  <img src="docs/img/body_exploded.jpg" width="42%" alt="Exploded view of the printed body">
  <img src="docs/img/mast.jpg" width="19%" alt="Sensor mast">
</p>

## Status and roadmap

**Works on the robot:** localization, go-to-point driving with detours, safety
stops, watering, energy modes, telemetry, apps and OTA updates.

**Known limits:**

- Driving was measured indoors. On grass the robot has only done a 5 m drive.
- Sun seeking is verified in simulation, not yet in a garden.
- The enclosure is not watertight. Large ASA prints cracked, and the smaller parts
  that replaced them warped slightly at the joints.
- The obstacle camera sometimes stops in front of free ground, which slows the robot.

**Next:** a full season in the garden, a better sealed enclosure, battery charge
measured by current instead of voltage, and fewer false obstacle stops.

## Build and run

```sh
sh tools/host_tests.sh     # algorithm tests, only a C compiler needed
./dev.sh hub build         # body firmware, needs ESP-IDF 6.1
./dev.sh node build        # mast head
./dev.sh tagcam build      # obstacle camera
```

More: [developer documentation](docs/DEVELOPMENT.md), [web panel with a simulated
robot](ui/README.md). In Polish: [architecture](docs/ARCHITEKTURA.md) and
[test journal](docs/DZIENNIK_TESTOW.md), with raw data in [`testy/`](testy).

## Author

**Robert Jacak**, Computer Science and Intelligent Systems, AGH University of Krakow.
I am looking for work in embedded systems and robotics.
