# SmartPower RD

IoT electrical monitoring with automatic transfer to an inverter and remote notification, built on a
multitasking architecture (FreeRTOS) on the ESP32.

*Artificial Intelligence and Internet of Things* course project, ITLA (2026). Author: Cristian Carrera.
Code comments, serial messages and the Python examples are in English. Variable, function and file names stay in
Spanish, as do the MQTT topics, JSON keys and state names the devices exchange. The research report in `docs/` is
the original course deliverable and is in Spanish.

## Contents

```
SmartPowerRD/                        main project (ESP32 + FreeRTOS)
  SmartPowerRD.ino                     5 tasks, queues, mutex and semaphores
  diagram.json                         wiring ready for the Wokwi simulator
  libraries.txt                        dependencies

SmartPowerRD_ArduinoCloud/           variant connected to Arduino Cloud (setup guide included)

docs/                                research report (PDF and Word, in Spanish)

ejemplos_concurrencia/               the six demonstrations used in the report
  01_secuencial_bloqueante/            the problem: delay() freezes everything
  02_multitarea_cooperativa/           concurrency with millis(), single core
  03_hilos_freertos/                   priority preemption on two cores
  04_condicion_de_carrera_mutex/       a race condition, and its fix with a mutex
  05_distribuido_mqtt/                 ESP32 node + Python gateway
  06_python_hilos_vs_procesos/         timed threads vs. processes (GIL)
```

## Running it

**In the simulator, no hardware needed.** Create a project at [wokwi.com](https://wokwi.com) (Arduino UNO
for examples 1 and 2, ESP32 for the rest), paste the `.ino` into the sketch tab and `diagram.json` into
its tab. The circuit appears already wired. The main project needs two libraries: **LiquidCrystal I2C**
and **PubSubClient** (listed in `libraries.txt`).

**In Python (example 6).** Nothing to install:

```bash
python ejemplos_concurrencia/06_python_hilos_vs_procesos/concurrencia_comparada.py
```

`salida_de_la_corrida.txt` keeps the output of the run quoted in the report (in Spanish, as the script printed it at
the time): 7.87x speed-up with threads on waiting work, 0.99x on CPU-bound work, and 74.9 % of operations lost
when shared data is left unprotected.

## Task architecture

| Task | Core | Priority | Period | Responsibility |
|---|---|---|---|---|
| Sampling | 1 | 3 | 50 ms | Reads the ADC and publishes to the queue |
| Control | 1 | 2 | event-driven | State machine and transfer relay |
| Display | 1 | 1 | 500 ms | I2C LCD |
| Network | 0 | 1 | 5 s or event | WiFi and MQTT |
| Diagnostics | 0 | 0 | 10 s | Free stack per task and heap |

Synchronization: a producer/consumer queue, a mutex over shared state, a binary semaphore to signal
events, and `portMUX_TYPE` for the interrupt's critical section.

## Checks

Install the test dependency and check that the simulator's default inputs start in the normal voltage
range and below the configured inverter limit:

```bash
python -m pip install -r requirements-dev.txt
python -m pytest -q
```

The seven sketches were compiled with Arduino CLI 1.6.1 and finish without errors:

| Sketch | Board | Core | Program storage |
|---|---|---|---|
| `01_secuencial_bloqueante` | Arduino Uno | `arduino:avr` 1.8.8 | 10 % |
| `02_multitarea_cooperativa` | Arduino Uno | `arduino:avr` 1.8.8 | 11 % |
| `03_hilos_freertos` | ESP32 | `esp32:esp32` 4.0.0 | 22 % |
| `04_condicion_de_carrera_mutex` | ESP32 | `esp32:esp32` 4.0.0 | 22 % |
| `05_distribuido_mqtt` | ESP32 | `esp32:esp32` 4.0.0 | 74 % |
| `SmartPowerRD` | ESP32 | `esp32:esp32` 4.0.0 | 81 % |
| `SmartPowerRD_ArduinoCloud` | ESP32 | `esp32:esp32` 4.0.0 | 92 % |

```bash
arduino-cli compile -b esp32:esp32:esp32 SmartPowerRD
```

These compile results are from before the comments and messages were translated to English (2026-12-21). That change
touched only comments and text strings, and the sketches have not been compiled again since.

Compiling does not replace a test on the board: the sensors, the relay and the transfer to an inverter have not been
validated on physical hardware by these checks.

## Scope and safety

- This is a course project meant to run in the Wokwi simulator, not a certified electrical installation.
- `test.mosquitto.org` is a **public** broker. It is fine for a demo but not for a real installation,
  because a consumption pattern reveals when a home is empty.
- Always work on a de-energized installation before connecting anything to real 120 V AC.

## License

MIT. See [LICENSE](LICENSE).
