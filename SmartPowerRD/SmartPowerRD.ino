/*
  ============================================================================
  SmartPower RD - Home energy monitor with automatic transfer to an
                  inverter and remote notification
  ============================================================================
  Course      : Artificial Intelligence and Internet of Things (2026-C-2)
  Professor   : Luis Bessewell Feliz
  Student     : Cristian Carrera
  Institution : Instituto Tecnologico de Las Americas (ITLA)
  Board       : ESP32 DevKit v1 / DevKit-C v4 (Arduino core 3.x)
  Version     : 2.0 - incorporates the instructor's feedback

  ----------------------------------------------------------------------------
  WHAT CHANGED IN VERSION 2.0 AND WHY
  ----------------------------------------------------------------------------
  The first version measured a SINGLE phase, did not watch the state of the
  battery bank, and -the most serious flaw- the monitor itself was powered
  from the grid. In other words: in a blackout the device shut down at the
  exact moment it was built for. The corrections:

  1. SPLIT PHASE (120/240 V). The TWO lines are measured separately.
  2. ITS OWN BACKUP. The device runs from the inverter's 12 V bus and
     watches the battery voltage.
  3. WHAT IS PROTECTED. Protecting the appliances is separated from
     protecting the inverter, with a load-shedding relay for non-essential
     loads.
  4. LOCAL LOG. A microSD card stores every event BEFORE trying to send it,
     and records separately whether the send succeeded. Without this, a
     blackout that takes down the router is lost without a trace; and the
     most severe blackouts are exactly the ones that take down the router.

  ============================================================================
  1. ONE PHASE OR TWO PHASES?
  ============================================================================
  In the Dominican Republic, the residential service comes in two forms:

    TWO-WIRE SINGLE PHASE (120 V)
      One live line and one neutral. Apartments and small homes, with no
      240 V equipment.

    THREE-WIRE SINGLE PHASE or "SPLIT PHASE" (120/240 V)   <- the general case
      TWO live lines (L1 and L2) 180 degrees out of phase, plus a neutral.
      Each line to neutral is 120 V; between the two lines, 240 V.
      It is the usual setup in homes with air conditioning, an electric
      water heater, a stove or a water pump.

  WHY MEASURING A SINGLE LINE IS NOT ENOUGH:

    a) LOST PHASE. A fuse on the utility's transformer can open and leave
       just ONE line without service. If the monitor only watches L1 and L2
       is the one that dies, the system never notices: half the house loses
       power and the 240 V equipment starts on half voltage, which is the
       fastest way to burn out an air conditioner's compressor.

    b) LOST NEUTRAL. It is the most destructive fault in a residential
       installation. If the neutral comes loose, the two lines end up in
       series through the loads: the line with less load RISES toward 200 V
       or more and the other one COLLAPSES. With a single sensor this is
       invisible; with two it is detected instantly, because the sum of both
       stays near 240 while the imbalance between them shoots up.

  DESIGN DECISION: the general split-phase case is implemented. For a simple
  single-phase home, setting MONOFASICO to true is enough; the same code then
  ignores the second line.

  ============================================================================
  2. WHAT IS PROTECTED: THE INVERTER OR THE APPLIANCES?
  ============================================================================
  These are TWO different and sometimes opposing goals. It is better to
  decide it than to leave it implicit:

  SCENARIO A - Protect the APPLIANCES (with an inverter)
      When the voltage is dangerous, the load is transferred to the
      inverter. The equipment stays powered with a clean wave. This is the
      main goal.

  SCENARIO B - Protect the INVERTER (and the battery bank)
      Here the conflict appears: the inverter handles 2400 W and the home
      may draw 5000 W. Transferring everything overloads it and it shuts
      down to protect itself, and then even the refrigerator is lost.
      The fix is LOAD SHEDDING: a second relay cuts the NON-essential
      circuits (air conditioning, water heater, dryer) and keeps the
      essential ones alive (fridge, lights, communications).
      The battery is watched too: below 11.8 V everything non-essential is
      cut, because discharging lead-acid below 50 % halves its life.

  SCENARIO C - WITHOUT an inverter
      Many homes do not have one. Then the system cannot provide continuity,
      but it CAN protect: it opens the contactor and disconnects the house
      from the grid when the voltage is dangerous, warns, and reconnects
      when things are back to normal. Enabled by setting HAY_INVERSOR to
      false.

  ============================================================================
  3. THE MONITOR'S OWN BATTERY (the most important point)
  ============================================================================
  The instructor pointed out a real flaw in version 1: while the program
  tries to reconnect, or when the power goes out, the device stops watching
  the voltage. These are TWO different problems with TWO different
  solutions, and it is worth not mixing them up:

    SOFTWARE PROBLEM: a slow task blocks the critical one.
      -> Solution: FreeRTOS. The network task lives on Core 0 and can block
         for 8 seconds reconnecting without the sampling, which runs on
         Core 1 at a higher priority, losing a single cycle.

    HARDWARE PROBLEM: in a blackout the device loses power.
      -> Solution: backup power. No software architecture saves a
         microcontroller that is switched off.

  HOW THE SECOND ONE IS SOLVED:
  Instead of powering the ESP32 from the 120 V AC with an HLK-PM01 supply,
  it is powered from the inverter's 12 V BATTERY BANK BUS, with a step-down
  converter (MP1584 or LM2596) to 5 V. Advantages:

    - The monitor stays alive for the whole blackout, which is exactly when
      its data is worth something: it can time the outage, count it and warn.
    - There is no second battery to maintain.
    - It can also MEASURE the bank voltage, so it can estimate the remaining
      runtime and warn before the inverter shuts itself off.

  A voltage divider (100k / 33k) is added to read the 12 V with the ESP32's
  3.3 V ADC. For a home WITHOUT an inverter, the alternative is an 18650 cell
  with a TP4056 module and a boost converter to 5 V.

  ============================================================================
  WIRING
  ============================================================================
     GPIO 34 (ADC) .. voltage sensor  LINE 1  (ZMPT101B)
     GPIO 39 (ADC) .. voltage sensor  LINE 2  (ZMPT101B)
     GPIO 35 (ADC) .. current sensor  LINE 1  (SCT-013-030)
     GPIO 36 (ADC) .. current sensor  LINE 2  (SCT-013-030)
     GPIO 33 (ADC) .. battery bank voltage (100k/33k divider)
     GPIO 26 ........ TRANSFER relay (grid <-> inverter)
     GPIO 25 ........ LOAD-SHEDDING relay (cuts non-essential loads)
     GPIO  4 ........ green LED   - grid OK
     GPIO  2 ........ yellow LED  - running from the inverter
     GPIO 13 ........ red LED     - alarm
     GPIO 27 ........ buzzer
     GPIO 14 ........ mute button (INPUT_PULLUP, with interrupt)
     GPIO 21/22 ..... 16x2 I2C LCD
     GPIO 5 ......... microSD module CS (SPI: MOSI 23, MISO 19, SCK 18)

  In the simulation the sensors are replaced by potentiometers, which make
  it possible to trigger each fault at will during the demo.
  ============================================================================
*/
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <SPI.h>
#include <SD.h>

#if __has_include("secrets.h")
  #include "secrets.h"
#else
  #define WIFI_SSID         "Wokwi-GUEST"
  #define WIFI_PASSWORD     ""
  #define WIFI_CANAL        6
  #define MQTT_SERVIDOR     "test.mosquitto.org"
  #define MQTT_PUERTO       1883
  #define MQTT_CLIENTE_ID   "smartpower-rd-node"
  #define TOPICO_TELEMETRIA "itla/smartpower-rd/telemetria"
  #define TOPICO_ALERTAS    "itla/smartpower-rd/alertas"
  #define TOPICO_COMANDOS   "itla/smartpower-rd/comandos"
#endif

// ---------------------------------------------------------------------------
// INSTALLATION SETTINGS
// These two constants adapt the same program to the three situations
// described above, without touching a single line of logic.
// ---------------------------------------------------------------------------
const bool MONOFASICO   = false;  // true = two-wire 120 V (ignores L2)
const bool HAY_INVERSOR = true;   // false = only disconnects and warns

// ---------------------------------------------------------------------------
// Pin map
// ---------------------------------------------------------------------------
const uint8_t PIN_V_L1     = 34;
const uint8_t PIN_V_L2     = 39;
const uint8_t PIN_I_L1     = 35;
const uint8_t PIN_I_L2     = 36;
const uint8_t PIN_V_BAT    = 33;

const uint8_t PIN_RELE_TRANSFER  = 26;
const uint8_t PIN_RELE_DESLASTRE = 25;
const uint8_t PIN_LED_RED        = 4;
const uint8_t PIN_LED_INVERSOR   = 2;
const uint8_t PIN_LED_ALARMA     = 13;
const uint8_t PIN_ZUMBADOR       = 27;
const uint8_t PIN_BOTON_SILENCIO = 14;
const uint8_t PIN_SD_CS          = 5;    // SPI: MOSI 23, MISO 19, SCK 18

const char *ARCHIVO_LOG = "/smartpower.csv";

// ---------------------------------------------------------------------------
// Calibration
// ---------------------------------------------------------------------------
const float VOLTAJE_MAXIMO   = 260.0;   // ZMPT101B full scale
const float CORRIENTE_MAXIMA =  30.0;   // SCT-013-030 full scale
const float BATERIA_MAXIMA   =  15.0;   // divider full scale
const float ADC_MAXIMO       = 4095.0;  // ESP32 12-bit ADC

// Grid thresholds (Dominican residential standard: 120 V / 60 Hz)
const float V_MINIMO_SEGURO = 100.0;
const float V_MAXIMO_SEGURO = 135.0;
const float V_APAGON        =  40.0;

// Imbalance between lines that gives away a LOST NEUTRAL.
// Under normal conditions L1 and L2 differ by no more than about 5 V.
const float DESBALANCE_CRITICO = 25.0;

// 12 V battery bank (lead-acid)
const float BAT_LLENA   = 12.7;   // 100 % at rest
const float BAT_BAJA    = 11.8;   // ~50 %: loads must be shed
const float BAT_CRITICA = 11.4;   // ~20 %: the inverter will shut down soon

// Inverter capacity. Above this, loads must be shed.
const float POTENCIA_MAXIMA_INVERSOR = 2400.0;   // watts

// Period of each task
const TickType_t PERIODO_MUESTREO = pdMS_TO_TICKS(50);
const TickType_t PERIODO_PANTALLA = pdMS_TO_TICKS(500);
const TickType_t PERIODO_RED      = pdMS_TO_TICKS(5000);

// ---------------------------------------------------------------------------
// System states. The order goes from least to most serious.
// ---------------------------------------------------------------------------
enum EstadoEnergia {
  RED_NORMAL,      // both lines within range
  RED_ANORMAL,     // grid present, but the voltage is dangerous
  FASE_PERDIDA,    // one line died and the other is still live
  NEUTRO_PERDIDO,  // severe imbalance: the most destructive fault
  APAGON,          // no grid on either line
  MODO_INVERSOR    // the load has already been transferred
};

const char *NOMBRE_ESTADO[] = {
  "RED_NORMAL", "RED_ANORMAL", "FASE_PERDIDA",
  "NEUTRO_PERDIDO", "APAGON", "MODO_INVERSOR"
};

struct Muestra {
  float    voltajeL1;
  float    voltajeL2;
  float    corrienteL1;
  float    corrienteL2;
  float    voltajeBateria;
  float    potencia;
  uint32_t marcaTiempo;
};

struct EstadoSistema {
  float         voltajeL1;
  float         voltajeL2;
  float         corrienteL1;
  float         corrienteL2;
  float         potencia;
  float         energiaWh;
  float         voltajeBateria;
  uint8_t       porcentajeBateria;
  EstadoEnergia estado;
  uint32_t      cortesDetectados;
  uint32_t      msEnInversor;
  bool          alarmaSilenciada;
  bool          deslastreActivo;
};

// ---------------------------------------------------------------------------
// LOCAL LOG ON MICROSD
// ---------------------------------------------------------------------------
// Between DETECTING a blackout and MANAGING TO SEND IT, a lot can happen: the
// WiFi may be down, the router may have gone off with the power, or the device
// itself may reboot. If the only record lives in the cloud, that event is
// lost and nobody even finds out it was lost.
//
// The solution is an append-only local log with
// two-step RECONCILIATION:
//
//    1. When the event is detected, a line with status PENDIENTE is written.
//    2. When MQTT confirms the publish, another CONFIRMADO line is appended
//       with the same sequence number.
//
// That way, when reviewing the file, any sequence that has PENDIENTE and not
// its CONFIRMADO is an event that really happened but never reached
// the cloud. That is exactly the data the machine learning model needs,
// because the blackouts that take down communications are the most
// severe and are precisely the ones that would be lost.
//
// CONCURRENCY NOTE: the SD library is NOT thread-safe. That is why
// ONE SINGLE task touches the card (tareaRegistro) and the others talk to it through
// queues. It is the same rule as the mutex, applied to a peripheral.
// ---------------------------------------------------------------------------
struct Evento {
  uint32_t      secuencia;
  uint32_t      marcaTiempo;
  EstadoEnergia estado;
  float         voltajeL1;
  float         voltajeL2;
  float         bateria;
  bool          confirmacion;   // false = new event, true = send acknowledgment
};

QueueHandle_t colaEventos = NULL;   // control and network -> log
volatile uint32_t secuenciaEventos = 0;
volatile bool     hayTarjeta = false;

// ---------------------------------------------------------------------------
// Concurrency and hardware objects
// ---------------------------------------------------------------------------
QueueHandle_t     colaMuestras = NULL;
SemaphoreHandle_t mutexEstado  = NULL;
SemaphoreHandle_t semAlerta    = NULL;

EstadoSistema estado;

LiquidCrystal_I2C lcd(0x27, 16, 2);
WiFiClient   clienteWiFi;
PubSubClient mqtt(clienteWiFi);

volatile uint32_t pulsacionesBoton = 0;
portMUX_TYPE muxBoton = portMUX_INITIALIZER_UNLOCKED;

TaskHandle_t hMuestreo, hControl, hPantalla, hRed, hRegistro;

// ---------------------------------------------------------------------------
void IRAM_ATTR isrBotonSilencio() {
  static uint32_t ultima = 0;
  uint32_t ahora = millis();
  if (ahora - ultima < 250) return;
  ultima = ahora;

  portENTER_CRITICAL_ISR(&muxBoton);
  pulsacionesBoton++;
  portEXIT_CRITICAL_ISR(&muxBoton);
}

// ===========================================================================
// TASK 1 - Sampling            (Core 1, priority 3)
// The only task that touches the ADC. It now reads five channels instead of two.
// ===========================================================================
void tareaMuestreo(void *p) {
  TickType_t ultimoDespertar = xTaskGetTickCount();
  Muestra m;

  for (;;) {
    m.voltajeL1   = (analogRead(PIN_V_L1)  / ADC_MAXIMO) * VOLTAJE_MAXIMO;
    m.corrienteL1 = (analogRead(PIN_I_L1)  / ADC_MAXIMO) * CORRIENTE_MAXIMA;

    if (MONOFASICO) {
      // A two-wire service has no L2. L1 is copied so the
      // imbalance logic does not trigger false alarms.
      m.voltajeL2   = m.voltajeL1;
      m.corrienteL2 = 0;
    } else {
      m.voltajeL2   = (analogRead(PIN_V_L2) / ADC_MAXIMO) * VOLTAJE_MAXIMO;
      m.corrienteL2 = (analogRead(PIN_I_L2) / ADC_MAXIMO) * CORRIENTE_MAXIMA;
    }

    m.voltajeBateria = (analogRead(PIN_V_BAT) / ADC_MAXIMO) * BATERIA_MAXIMA;

    // Total power of the home: the sum of the two lines.
    m.potencia = (m.voltajeL1 * m.corrienteL1 + m.voltajeL2 * m.corrienteL2) * 0.92;
    m.marcaTiempo = millis();

    if (xQueueSend(colaMuestras, &m, 0) != pdTRUE) {
      Muestra descartada;
      xQueueReceive(colaMuestras, &descartada, 0);
      xQueueSend(colaMuestras, &m, 0);
    }

    vTaskDelayUntil(&ultimoDespertar, PERIODO_MUESTREO);
  }
}

// ===========================================================================
// TASK 2 - Control and protection   (Core 1, priority 2)
// ===========================================================================
void tareaControl(void *p) {
  Muestra m;
  EstadoEnergia estadoAnterior = RED_NORMAL;
  uint32_t ultimoCalculo = millis();
  uint32_t ultimaPulsacionAtendida = 0;
  uint32_t inicioApagon = 0;

  for (;;) {
    if (xQueueReceive(colaMuestras, &m, portMAX_DELAY) != pdTRUE) continue;

    EstadoEnergia nuevoEstado = evaluarRed(m, estadoAnterior, inicioApagon);

    // --- Decide on load shedding -----------------------------------------
    // Two independent reasons to cut the non-essential loads:
    // the consumption exceeds what the inverter can handle, or the battery
    // is below 50 %.
    bool enBateria = (nuevoEstado == MODO_INVERSOR || nuevoEstado == APAGON);
    bool deslastrar = HAY_INVERSOR && enBateria &&
                      (m.potencia > POTENCIA_MAXIMA_INVERSOR ||
                       m.voltajeBateria < BAT_BAJA);

    // --- Actuators --------------------------------------------------------
    if (HAY_INVERSOR) {
      digitalWrite(PIN_RELE_TRANSFER, nuevoEstado != RED_NORMAL);
    } else {
      // Scenario C: without an inverter the relay only DISCONNECTS the home from a
      // dangerous grid. There is nowhere to transfer to, but there is something to protect.
      digitalWrite(PIN_RELE_TRANSFER, nuevoEstado == RED_NORMAL);
    }
    digitalWrite(PIN_RELE_DESLASTRE, deslastrar);

    digitalWrite(PIN_LED_RED,      nuevoEstado == RED_NORMAL);
    digitalWrite(PIN_LED_INVERSOR, nuevoEstado == MODO_INVERSOR);
    digitalWrite(PIN_LED_ALARMA,   nuevoEstado == RED_ANORMAL ||
                                   nuevoEstado == FASE_PERDIDA ||
                                   nuevoEstado == NEUTRO_PERDIDO ||
                                   nuevoEstado == APAGON);

    // --- Mute button -----------------------------------------------------
    uint32_t pulsaciones;
    portENTER_CRITICAL(&muxBoton);
    pulsaciones = pulsacionesBoton;
    portEXIT_CRITICAL(&muxBoton);
    bool silenciar = (pulsaciones != ultimaPulsacionAtendida);
    if (silenciar) ultimaPulsacionAtendida = pulsaciones;

    // --- Critical section: as short as possible -------------------------
    if (xSemaphoreTake(mutexEstado, pdMS_TO_TICKS(100)) == pdTRUE) {
      uint32_t ahora   = millis();
      uint32_t deltaMs = ahora - ultimoCalculo;
      ultimoCalculo = ahora;

      estado.voltajeL1         = m.voltajeL1;
      estado.voltajeL2         = m.voltajeL2;
      estado.corrienteL1       = m.corrienteL1;
      estado.corrienteL2       = m.corrienteL2;
      estado.potencia          = m.potencia;
      estado.energiaWh        += m.potencia * (deltaMs / 3600000.0);
      estado.voltajeBateria    = m.voltajeBateria;
      estado.porcentajeBateria = porcentajeBateria(m.voltajeBateria);
      estado.estado            = nuevoEstado;
      estado.deslastreActivo   = deslastrar;

      if (silenciar) estado.alarmaSilenciada = !estado.alarmaSilenciada;
      if (nuevoEstado == APAGON && estadoAnterior != APAGON) {
        estado.cortesDetectados++;
      }
      if (nuevoEstado == MODO_INVERSOR) estado.msEnInversor += deltaMs;

      bool sonar = (nuevoEstado != RED_NORMAL) && !estado.alarmaSilenciada;
      xSemaphoreGive(mutexEstado);

      // Different sound depending on severity: a lost neutral and a critical
      // battery deserve a higher, unmistakable tone.
      if (sonar) {
        bool urgente = (nuevoEstado == NEUTRO_PERDIDO) ||
                       (m.voltajeBateria < BAT_CRITICA && enBateria);
        tone(PIN_ZUMBADOR, urgente ? 3000 : 2000, 120);
      } else {
        noTone(PIN_ZUMBADOR);
      }
    }

    if (nuevoEstado != estadoAnterior) {
      Serial.printf("[CONTROL] %s  L1=%.1fV L2=%.1fV Bat=%.2fV\n",
                    NOMBRE_ESTADO[nuevoEstado], m.voltajeL1, m.voltajeL2,
                    m.voltajeBateria);

      // The event is logged BEFORE trying to send it. If the device dies
      // in the attempt, the fact is already written on the card.
      Evento ev;
      ev.secuencia    = ++secuenciaEventos;
      ev.marcaTiempo  = millis();
      ev.estado       = nuevoEstado;
      ev.voltajeL1    = m.voltajeL1;
      ev.voltajeL2    = m.voltajeL2;
      ev.bateria      = m.voltajeBateria;
      ev.confirmacion = false;
      xQueueSend(colaEventos, &ev, 0);

      xSemaphoreGive(semAlerta);
      estadoAnterior = nuevoEstado;
    }
  }
}

// ---------------------------------------------------------------------------
// State machine for the service entrance.
// The checks go from MOST SERIOUS to least serious, because a serious
// fault can look like a minor one if only one line is watched.
// ---------------------------------------------------------------------------
EstadoEnergia evaluarRed(const Muestra &m, EstadoEnergia anterior,
                         uint32_t &inicioApagon) {

  bool vivaL1 = m.voltajeL1 >= V_APAGON;
  bool vivaL2 = m.voltajeL2 >= V_APAGON;
  float desbalance = fabs(m.voltajeL1 - m.voltajeL2);

  // 1) TOTAL BLACKOUT: neither line has voltage.
  if (!vivaL1 && !vivaL2) {
    if (anterior != APAGON && anterior != MODO_INVERSOR) {
      inicioApagon = millis();
      return APAGON;
    }
    // It waits 200 ms before confirming, so a flicker does not cause a switch.
    return (millis() - inicioApagon >= 200) ? MODO_INVERSOR : APAGON;
  }

  // 2) LOST NEUTRAL: both live but badly unbalanced. It is the most
  //    destructive, so it is checked before anything else.
  if (!MONOFASICO && vivaL1 && vivaL2 && desbalance > DESBALANCE_CRITICO) {
    return NEUTRO_PERDIDO;
  }

  // 3) LOST PHASE: one live and the other not. Invisible with a single sensor.
  if (!MONOFASICO && (vivaL1 != vivaL2)) {
    return FASE_PERDIDA;
  }

  // 4) Voltage out of range on either line.
  if (m.voltajeL1 < V_MINIMO_SEGURO || m.voltajeL1 > V_MAXIMO_SEGURO) {
    return RED_ANORMAL;
  }
  if (!MONOFASICO &&
      (m.voltajeL2 < V_MINIMO_SEGURO || m.voltajeL2 > V_MAXIMO_SEGURO)) {
    return RED_ANORMAL;
  }

  return RED_NORMAL;
}

// ---------------------------------------------------------------------------
// State-of-charge estimate for a 12 V lead-acid bank.
// It is a linear approximation between 11.4 V (20 %) and 12.7 V (100 %); it is for
// warning the user, not for an engineering calculation.
// ---------------------------------------------------------------------------
uint8_t porcentajeBateria(float v) {
  if (v >= BAT_LLENA)   return 100;
  if (v <= BAT_CRITICA) return 20;
  return (uint8_t)(20 + (v - BAT_CRITICA) * 80.0 / (BAT_LLENA - BAT_CRITICA));
}

// ===========================================================================
// TASK 3 - Local display         (Core 1, priority 1)
// ===========================================================================
void tareaPantalla(void *p) {
  TickType_t ultimoDespertar = xTaskGetTickCount();
  const char *corto[] = { "GRD OK", "BAD V.", "PH.LST", "N.LOST",
                          "BLKOUT", "INVRTR" };

  for (;;) {
    EstadoSistema c;
    if (xSemaphoreTake(mutexEstado, pdMS_TO_TICKS(200)) == pdTRUE) {
      c = estado;
      xSemaphoreGive(mutexEstado);

      // Row 1: both lines, which is what version 1 did not show.
      lcd.setCursor(0, 0);
      if (MONOFASICO) {
        lcd.printf("%5.1fV %5.2fA  ", c.voltajeL1, c.corrienteL1);
      } else {
        lcd.printf("L1%5.1f L2%5.1f ", c.voltajeL1, c.voltajeL2);
      }

      // Row 2: state, battery and load-shedding flag.
      lcd.setCursor(0, 1);
      lcd.printf("%-6s B%3u%% %s", corto[c.estado], c.porcentajeBateria,
                 c.deslastreActivo ? "LS" : "  ");
    }
    vTaskDelayUntil(&ultimoDespertar, PERIODO_PANTALLA);
  }
}

// ===========================================================================
// TASK 4 - Communications        (Core 0, priority 1)
// This is where the dangerous blocking lives. Isolated on the other core, an
// 8-second reconnect does not delay detecting a fault.
// ===========================================================================
void tareaRed(void *p) {
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD, WIFI_CANAL);
  mqtt.setServer(MQTT_SERVIDOR, MQTT_PUERTO);

  for (;;) {
    bool porEvento = (xSemaphoreTake(semAlerta, PERIODO_RED) == pdTRUE);

    // The sequence number is captured the moment it wakes up. If the
    // control task detected another event while publishing, the acknowledgment would
    // still point to the one that woke this task, not the most recent one.
    uint32_t seqEvento = secuenciaEventos;

    if (WiFi.status() != WL_CONNECTED) {
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD, WIFI_CANAL);
      vTaskDelay(pdMS_TO_TICKS(500));
      continue;
    }
    if (!mqtt.connected()) {
      mqtt.connect(MQTT_CLIENTE_ID);
      vTaskDelay(pdMS_TO_TICKS(500));
      continue;
    }
    mqtt.loop();

    EstadoSistema c;
    if (xSemaphoreTake(mutexEstado, pdMS_TO_TICKS(200)) != pdTRUE) continue;
    c = estado;
    xSemaphoreGive(mutexEstado);

    char carga[384];
    snprintf(carga, sizeof(carga),
             "{\"nodo\":\"%s\",\"v_l1\":%.1f,\"v_l2\":%.1f,"
             "\"i_l1\":%.2f,\"i_l2\":%.2f,\"w\":%.1f,\"wh\":%.2f,"
             "\"bat_v\":%.2f,\"bat_pct\":%u,\"estado\":\"%s\","
             "\"cortes\":%u,\"seg_inv\":%u,\"deslastre\":%s}",
             MQTT_CLIENTE_ID, c.voltajeL1, c.voltajeL2,
             c.corrienteL1, c.corrienteL2, c.potencia, c.energiaWh,
             c.voltajeBateria, c.porcentajeBateria, NOMBRE_ESTADO[c.estado],
             c.cortesDetectados, c.msEnInversor / 1000,
             c.deslastreActivo ? "true" : "false");

    mqtt.publish(TOPICO_TELEMETRIA, carga);

    if (porEvento) {
      bool enviado = mqtt.publish(TOPICO_ALERTAS, carga);

      // The acknowledgment is only sent if the broker accepted the publish. That way the
      // file tells apart what happened from what also reached the cloud.
      if (enviado) {
        Evento acuse;
        acuse.secuencia    = seqEvento;
        acuse.marcaTiempo  = millis();
        acuse.estado       = c.estado;
        acuse.voltajeL1    = c.voltajeL1;
        acuse.voltajeL2    = c.voltajeL2;
        acuse.bateria      = c.voltajeBateria;
        acuse.confirmacion = true;
        xQueueSend(colaEventos, &acuse, 0);
      }
    }

    Serial.printf("[NET] %s -> %s\n", porEvento ? "ALERT" : "periodic", carga);
  }
}

// ===========================================================================
// TASK 6 - microSD log             (Core 0, priority 1)
// The only task that touches the card. The others talk to it through a queue, because the
// SD library is not thread-safe and writing is slow (tens of ms).
// ===========================================================================
void tareaRegistro(void *p) {
  Evento ev;

  for (;;) {
    if (xQueueReceive(colaEventos, &ev, portMAX_DELAY) != pdTRUE) continue;
    if (!hayTarjeta) continue;

    File f = SD.open(ARCHIVO_LOG, FILE_APPEND);
    if (!f) {
      Serial.println(F("[SD] Could not open the log file"));
      hayTarjeta = false;          // stop trying until reboot
      continue;
    }

    // Format: secuencia,ms,tipo,estado,L1,L2,bateria (sequence, ms, type, state, L1, L2, battery)
    f.printf("%u,%u,%s,%s,%.1f,%.1f,%.2f\n",
             ev.secuencia, ev.marcaTiempo,
             ev.confirmacion ? "CONFIRMADO" : "PENDIENTE",
             NOMBRE_ESTADO[ev.estado],
             ev.voltajeL1, ev.voltajeL2, ev.bateria);
    f.close();

    Serial.printf("[SD] #%u %s %s\n", ev.secuencia,
                  ev.confirmacion ? "CONFIRMADO" : "PENDIENTE",
                  NOMBRE_ESTADO[ev.estado]);
  }
}

// ---------------------------------------------------------------------------
// Prepares the card and writes the header if the file is new.
// ---------------------------------------------------------------------------
bool iniciarTarjeta() {
  if (!SD.begin(PIN_SD_CS)) {
    Serial.println(F("[SD] No card detected. The system keeps running without a log."));
    return false;
  }

  bool nuevo = !SD.exists(ARCHIVO_LOG);
  File f = SD.open(ARCHIVO_LOG, FILE_APPEND);
  if (!f) return false;

  if (nuevo) {
    f.println(F("secuencia,ms,tipo,estado,voltaje_l1,voltaje_l2,bateria"));
  }
  // Startup marker: makes it possible to spot unexpected reboots when analyzing
  // the file, which is an interesting data point in itself.
  f.printf("0,%u,ARRANQUE,-,0.0,0.0,0.00\n", millis());
  f.close();

  Serial.print(F("[SD] Log ready at "));
  Serial.println(ARCHIVO_LOG);
  return true;
}

// ===========================================================================
// TASK 5 - Diagnostics           (Core 0, priority 0)
// ===========================================================================
void tareaDiagnostico(void *p) {
  for (;;) {
    Serial.println(F("---- Free stack per task (words) ----"));
    Serial.printf("  Sampling : %u\n", uxTaskGetStackHighWaterMark(hMuestreo));
    Serial.printf("  Control  : %u\n", uxTaskGetStackHighWaterMark(hControl));
    Serial.printf("  Display  : %u\n", uxTaskGetStackHighWaterMark(hPantalla));
    Serial.printf("  Network  : %u\n", uxTaskGetStackHighWaterMark(hRed));
    Serial.printf("  Log      : %u\n", uxTaskGetStackHighWaterMark(hRegistro));
    Serial.printf("  Free heap: %u bytes\n", ESP.getFreeHeap());
    Serial.printf("  SD card: %s   events: %u\n",
                  hayTarjeta ? "present" : "absent", secuenciaEventos);
    vTaskDelay(pdMS_TO_TICKS(10000));
  }
}

// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println(F("\n== SmartPower RD v2.0 - ITLA 2026-C-2 =="));
  Serial.printf("Service: %s   Inverter: %s\n",
                MONOFASICO ? "single phase 120 V" : "split phase 120/240 V",
                HAY_INVERSOR ? "yes" : "no");

  pinMode(PIN_RELE_TRANSFER,  OUTPUT);
  pinMode(PIN_RELE_DESLASTRE, OUTPUT);
  pinMode(PIN_LED_RED,        OUTPUT);
  pinMode(PIN_LED_INVERSOR,   OUTPUT);
  pinMode(PIN_LED_ALARMA,     OUTPUT);
  pinMode(PIN_ZUMBADOR,       OUTPUT);
  pinMode(PIN_BOTON_SILENCIO, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_BOTON_SILENCIO),
                  isrBotonSilencio, FALLING);

  Wire.begin(21, 22);
  lcd.init();
  lcd.backlight();
  lcd.print("SmartPower RD 2.0");
  lcd.setCursor(0, 1);
  lcd.print("ITLA");

  estado = {0, 0, 0, 0, 0, 0, 0, 0, RED_NORMAL, 0, 0, false, false};

  colaMuestras = xQueueCreate(10, sizeof(Muestra));
  colaEventos  = xQueueCreate(20, sizeof(Evento));
  mutexEstado  = xSemaphoreCreateMutex();
  semAlerta    = xSemaphoreCreateBinary();
  if (!colaMuestras || !colaEventos || !mutexEstado || !semAlerta) {
    Serial.println(F("ERROR: could not create the FreeRTOS objects"));
    while (true) delay(1000);
  }

  // The card is optional: if it is missing, the system keeps protecting the house
  // and only loses the history. A safety function must never depend
  // on a convenience peripheral.
  hayTarjeta = iniciarTarjeta();

  xTaskCreatePinnedToCore(tareaMuestreo,    "Muestreo",    2048, NULL, 3, &hMuestreo, 1);
  xTaskCreatePinnedToCore(tareaControl,     "Control",     4096, NULL, 2, &hControl,  1);
  xTaskCreatePinnedToCore(tareaPantalla,    "Pantalla",    4096, NULL, 1, &hPantalla, 1);
  xTaskCreatePinnedToCore(tareaRed,         "Red",         8192, NULL, 1, &hRed,      0);
  xTaskCreatePinnedToCore(tareaRegistro,    "Registro",    4096, NULL, 1, &hRegistro, 0);
  xTaskCreatePinnedToCore(tareaDiagnostico, "Diagnostico", 3072, NULL, 0, NULL,       0);

  delay(1500);
  lcd.clear();
}

// ---------------------------------------------------------------------------
// loop() is empty on purpose: in a FreeRTOS design everything lives in tasks.
// ---------------------------------------------------------------------------
void loop() {
  vTaskDelay(pdMS_TO_TICKS(1000));
}
