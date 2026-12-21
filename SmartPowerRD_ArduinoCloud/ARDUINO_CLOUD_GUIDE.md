# Step-by-step guide — SmartPower RD on Arduino Cloud

The assignment says (translated from Spanish): *"it would be inspiring to
carry out this Laboratory Case Study by programming the solution with
Arduino Cloud, virtually with its corresponding emulator, or physically
with your own Arduino and the Arduino IDE"*. This folder covers that part.

Everything is done in the browser, on the **free** plan, without buying
hardware.

The code keeps the Spanish names of the original lab (variables such as
`voltaje` = voltage and `corriente` = current), so this guide uses those
names exactly as they must be typed.

---

## What you will build

```
   [ESP32]  --WiFi-->  [Arduino Cloud]  -->  [Web dashboard + phone app]
    5 tasks              10 cloud              gauges, charts,
    FreeRTOS             variables             alarm switch
```

---

## Step 1 — Create the account

1. Go to <https://app.arduino.cc> and create an account (a Google account works).
2. The **Free** plan allows 1 Thing with up to 5 variables and 1 day of history.
   This project declares 10 variables, so there are two paths:
   - **Option A (free):** keep only 5 variables active. The five that best
     show the project are `voltaje`, `corriente`, `estadoRed`,
     `cortesDetectados` and `silenciarAlarma`. Comment out the other five
     `ArduinoCloud.addProperty(...)` lines in `thingProperties.h`.
   - **Option B:** the **Maker** plan (~US$6.99/month) lifts the limit. It
     only makes sense if the system will really stay installed.

> For the course deliverable, Option A is enough and costs nothing.

---

## Step 2 — Register the ESP32 as a device

The ESP32 is not an official Arduino board, so it is added as a *third party device*:

1. In the side menu: **Devices** → **ADD** → **Third party device**.
2. Type: **ESP32** → model: **DOIT ESP32 DEVKIT V1** (or the one you have).
3. Name it `SmartPowerRD`.
4. Arduino Cloud shows the **Device ID** and the **Secret Key**.

> **The Secret Key is shown ONLY ONCE.** Copy it right then. If you lose
> it, you have to delete the device and create it again. Download the PDF
> the platform offers.

5. Paste those two values into the files in this folder:
   - `Device ID` → in `thingProperties.h`, in `DEVICE_LOGIN_NAME`.
   - `Secret Key` → in `arduino_secrets.h`, in `SECRET_DEVICE_KEY`.
   - Also your WiFi network (**2.4 GHz**; the ESP32 cannot see 5 GHz networks).

---

## Step 3 — Create the Thing and its variables

1. **Things** → **CREATE THING** → name it `SmartPowerRD`.
2. Under **Associated Device**, select the device from step 2.
3. Under **Network**, type the name and password of your WiFi network.
4. **ADD VARIABLE** for each of these, with the exact name and type:

| Variable | Meaning | Type | Permission | Update |
|---|---|---|---|---|
| `voltaje` | voltage | float | Read Only | On change (Δ 0.5) |
| `corriente` | current | float | Read Only | On change (Δ 0.1) |
| `potencia` | power | float | Read Only | On change (Δ 10) |
| `energiaWh` | energy (Wh) | float | Read Only | Periodic 30 s |
| `estadoRed` | grid status | String | Read Only | On change |
| `cortesDetectados` | outages detected | int | Read Only | Periodic 30 s |
| `minutosEnInversor` | minutes on inverter | int | Read Only | Periodic 30 s |
| `silenciarAlarma` | silence alarm | bool | **Read & Write** | On change |
| `umbralMinimo` | minimum threshold | float | **Read & Write** | On change |
| `umbralMaximo` | maximum threshold | float | **Read & Write** | On change |

> On the free plan, create only the five listed in Step 1.

---

## Step 4 — Upload the code

1. Open the Thing's **Sketch** tab. Arduino Cloud will have generated its
   own `thingProperties.h` from the variables: **leave it as is**; it is
   equivalent to the one in this folder.
2. Delete the contents of the `.ino` and paste `SmartPowerRD_ArduinoCloud.ino`.
3. Open the `arduino_secrets.h` tab and fill in `SECRET_SSID` and
   `SECRET_OPTIONAL_PASS`.
4. Under **Libraries** (book icon), add **LiquidCrystal I2C**.
   `ArduinoIoTCloud` and `Arduino_ConnectionHandler` are already included.
5. Connect the ESP32 over USB and press **Upload**.
   - If you do not have the physical board, skip this: the code and the
     dashboard are delivered anyway, and the functional simulation is in Wokwi.

---

## Step 5 — Build the dashboard

**Dashboards** → **BUILD DASHBOARD** → add these widgets and link each one
to its variable:

| Widget | Variable | Settings |
|---|---|---|
| Gauge | `voltaje` | Min 0, Max 260, unit `V` |
| Gauge | `corriente` | Min 0, Max 30, unit `A` |
| Value | `potencia` | unit `W` |
| Chart | `voltaje` | history, to see the outages over time |
| Status / Value | `estadoRed` | large text |
| Value | `cortesDetectados` | daily counter |
| Value | `minutosEnInversor` | time on battery |
| **Switch** | `silenciarAlarma` | silences the buzzer from the phone |
| **Slider** | `umbralMinimo` | range 80–120 V |
| **Slider** | `umbralMaximo` | range 125–150 V |

With the **Arduino IoT Cloud Remote** app (Android/iOS) the same dashboard
shows on the phone, which is the goal of the project: knowing about a
blackout wherever you are.

---

## Step 6 — Test

1. Open the Thing's **Serial Monitor**. You should see:
   ```
   == SmartPower RD - Arduino Cloud - ITLA 2026-C-2 ==
   ...
   Conectado a Arduino Cloud: si
   ```
   (the last line means "Connected to Arduino Cloud: yes").
2. Turn the potentiometer (or the sensor input) until the voltage drops.
3. On the dashboard, `estadoRed` changes to `APAGON` (blackout) and then to
   `MODO INVERSOR` (inverter mode), and `cortesDetectados` goes up by one.
4. Press the `silenciarAlarma` **Switch** on the dashboard: the device's
   buzzer goes quiet. That is the way back, from the cloud to the hardware.

---

## What to be able to explain in the defense

This is the part that connects the lab with the theory in the report:

- **`ArduinoCloud.update()` is a slow call.** It negotiates TLS, reconnects
  WiFi and syncs variables; it can take seconds. The official examples put
  it in `loop()`.
- **In this project it cannot go in `loop()`.** It would share a thread
  with the routine that decides whether to switch the load to the
  inverter, and during a reconnection the system would stop watching the
  voltage exactly when it matters most.
- **That is why it lives in its own task, pinned to Core 0**, next to the
  WiFi stack. Sampling and control stay on Core 1, untouched.
- **The library is not thread-safe.** That is why the cloud variables are
  written by *a single* task, from a copy of the state taken under a mutex.
- **The proof that the architecture was right:** moving from MQTT to
  Arduino Cloud changed one task out of five. Nothing else was touched.

---

## Common problems

| Symptom | Usual cause |
|---|---|
| It does not connect to WiFi | The network is 5 GHz. The ESP32 only sees 2.4 GHz. |
| `Connection to Arduino IoT Cloud failed` | Device ID or Secret Key copied wrong. |
| The dashboard does not update | You went over the Free plan's variable limit. |
| It restarts on its own every few seconds | Not enough stack in the cloud task. Check the diagnostics task report and raise the `12288` value. |
| The LCD shows nothing | The I2C address is not `0x27`; try `0x3F`. |
