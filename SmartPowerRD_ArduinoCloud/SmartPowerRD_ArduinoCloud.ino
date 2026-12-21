/*
  ============================================================================
  SmartPower RD — ARDUINO CLOUD version
  ============================================================================
  Course      : Artificial Intelligence and Internet of Things (2026-C-2)
  Professor   : Luis Bessewell Feliz
  Student     : Cristian Carrera
  Institution : Instituto Tecnologico de Las Americas (ITLA)
  Board       : ESP32 DevKit v1 / DevKit-C v4 (third-party device in the cloud)
  ----------------------------------------------------------------------------
  WHAT CHANGES COMPARED WITH THE MQTT VERSION
  ----------------------------------------------------------------------------
  This is the same project solution, but connected to the Arduino Cloud
  platform instead of a self-run MQTT broker. Neither the protection logic
  nor the task architecture changes: ONLY the network task changes.

  That is, in itself, the proof that the architecture was well designed. If
  the five tasks had been mixed into a single loop(), changing the transport
  would have meant rewriting the whole program. Because the "communicate"
  responsibility was isolated, only one task was replaced.

  ----------------------------------------------------------------------------
  WHY ArduinoCloud.update() FORCES THE USE OF TASKS
  ----------------------------------------------------------------------------
  The ArduinoIoTCloud library requires ArduinoCloud.update() to be called
  often. That call:

      - negotiates TLS with Arduino's servers (it can take SECONDS),
      - reconnects WiFi if it dropped,
      - syncs all the cloud variables.

  In other words: it is exactly the kind of slow, unpredictable operation
  that cannot share a thread with an electrical protection routine that has
  to react in under 500 ms. Putting it in the main loop(), as the
  introductory examples do, means that during a reconnect the system stops
  watching the voltage.

  Here it lives in its own task, pinned to Core 0, next to the WiFi stack.
  Sampling and control stay on Core 1 and never notice a thing.

  ----------------------------------------------------------------------------
  THREAD SAFETY OF THE CLOUD VARIABLES
  ----------------------------------------------------------------------------
  The ArduinoIoTCloud library is NOT thread-safe. That is why a strict rule is
  applied, the same one the MQTT version already used:

      The cloud variables (voltaje, corriente, estadoRed...) are written
      ONLY from the network task, and their value comes from a copy of the
      shared state taken under the mutex.

  No other task touches a cloud variable. That way there are never two
  threads inside the library at the same time, which is the condition that
  would break it.

  ----------------------------------------------------------------------------
  WIRING
  ----------------------------------------------------------------------------
  Identical to the MQTT version (see diagram.json in the SmartPowerRD folder):

     GPIO 34 .. voltage sensor  (ZMPT101B / potentiometer in simulation)
     GPIO 35 .. current sensor  (SCT-013-030 / potentiometer)
     GPIO 26 .. transfer relay
     GPIO 25 .. green LED   - grid power present
     GPIO 33 .. yellow LED  - running from the inverter
     GPIO 32 .. red LED     - alarm
     GPIO 27 .. buzzer
     GPIO 14 .. mute button (INPUT_PULLUP, with interrupt)
     GPIO 21/22 . 16x2 I2C LCD
  ============================================================================
*/
*/

#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include "thingProperties.h"

// ---------------------------------------------------------------------------
// 1. Pins and calibration
// ---------------------------------------------------------------------------
const uint8_t PIN_SENSOR_VOLTAJE   = 34;
const uint8_t PIN_SENSOR_CORRIENTE = 35;
const uint8_t PIN_RELE_TRANSFER    = 26;
const uint8_t PIN_LED_RED          = 25;
const uint8_t PIN_LED_INVERSOR     = 33;
const uint8_t PIN_LED_ALARMA       = 32;
const uint8_t PIN_ZUMBADOR         = 27;
const uint8_t PIN_BOTON_SILENCIO   = 14;

const float VOLTAJE_MAXIMO   = 260.0;
const float CORRIENTE_MAXIMA =  30.0;
const float ADC_MAXIMO       = 4095.0;
const float V_APAGON         =  40.0;

const TickType_t PERIODO_MUESTREO = pdMS_TO_TICKS(50);
const TickType_t PERIODO_PANTALLA = pdMS_TO_TICKS(500);

// ---------------------------------------------------------------------------
// 2. Types
// ---------------------------------------------------------------------------
enum EstadoEnergia { RED_NORMAL, RED_ANORMAL, APAGON, MODO_INVERSOR };

const char *NOMBRE_ESTADO[] = { "RED NORMAL", "VOLTAJE ANORMAL",
                                "APAGON", "MODO INVERSOR" };

struct Muestra {
  float    voltaje;
  float    corriente;
  float    potencia;
  uint32_t marcaTiempo;
};

struct EstadoSistema {
  float         voltaje;
  float         corriente;
  float         potencia;
  float         energiaWh;
  EstadoEnergia estado;
  uint32_t      cortesDetectados;
  uint32_t      msEnInversor;
  bool          alarmaSilenciada;
};

// ---------------------------------------------------------------------------
// 3. Concurrency and hardware objects
// ---------------------------------------------------------------------------
QueueHandle_t     colaMuestras = NULL;
SemaphoreHandle_t mutexEstado  = NULL;
SemaphoreHandle_t semAlerta    = NULL;

EstadoSistema estado;

LiquidCrystal_I2C lcd(0x27, 16, 2);

volatile uint32_t pulsacionesBoton = 0;
portMUX_TYPE muxBoton = portMUX_INITIALIZER_UNLOCKED;

TaskHandle_t hMuestreo, hControl, hPantalla, hNube;

// ---------------------------------------------------------------------------
// 4. Arduino Cloud dashboard callbacks
//    They run inside ArduinoCloud.update(), that is, in the CLOUD TASK.
//    That is why they write to the shared state while holding the mutex, like
//    any other task. A cloud callback is not privileged code.
// ---------------------------------------------------------------------------
void onSilenciarAlarmaChange() {
  if (xSemaphoreTake(mutexEstado, pdMS_TO_TICKS(100)) == pdTRUE) {
    estado.alarmaSilenciada = silenciarAlarma;
    xSemaphoreGive(mutexEstado);
  }
  Serial.printf("[CLOUD] The dashboard %s the alarm\n",
                silenciarAlarma ? "muted" : "re-enabled");
}

void onUmbralMinimoChange() {
  Serial.printf("[CLOUD] New minimum threshold: %.1f V\n", umbralMinimo);
}

void onUmbralMaximoChange() {
  Serial.printf("[CLOUD] New maximum threshold: %.1f V\n", umbralMaximo);
}

// ---------------------------------------------------------------------------
// 5. Interrupt for the physical mute button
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

// ---------------------------------------------------------------------------
// 6. TASK 1 — Sampling            (Core 1, priority 3)
// ---------------------------------------------------------------------------
void tareaMuestreo(void *p) {
  TickType_t ultimoDespertar = xTaskGetTickCount();
  Muestra m;

  for (;;) {
    m.voltaje     = (analogRead(PIN_SENSOR_VOLTAJE)   / ADC_MAXIMO) * VOLTAJE_MAXIMO;
    m.corriente   = (analogRead(PIN_SENSOR_CORRIENTE) / ADC_MAXIMO) * CORRIENTE_MAXIMA;
    m.potencia    = m.voltaje * m.corriente * 0.92;
    m.marcaTiempo = millis();

    if (xQueueSend(colaMuestras, &m, 0) != pdTRUE) {
      Muestra descartada;
      xQueueReceive(colaMuestras, &descartada, 0);
      xQueueSend(colaMuestras, &m, 0);
    }
    vTaskDelayUntil(&ultimoDespertar, PERIODO_MUESTREO);
  }
}

// ---------------------------------------------------------------------------
// 7. TASK 2 — Control and protection   (Core 1, priority 2)
//    Uses the thresholds that come from the dashboard, with a local copy under the mutex.
// ---------------------------------------------------------------------------
void tareaControl(void *p) {
  Muestra m;
  EstadoEnergia estadoAnterior = RED_NORMAL;
  uint32_t ultimoCalculo = millis();
  uint32_t ultimaPulsacionAtendida = 0;
  uint32_t inicioApagon = 0;

  for (;;) {
    if (xQueueReceive(colaMuestras, &m, portMAX_DELAY) != pdTRUE) continue;

    // The user can change the thresholds from the web dashboard. They are read
    // into local variables so they do not change halfway through the evaluation.
    float vMin = umbralMinimo;
    float vMax = umbralMaximo;

    EstadoEnergia nuevoEstado;
    if (m.voltaje < V_APAGON) {
      if (estadoAnterior != APAGON && estadoAnterior != MODO_INVERSOR) {
        nuevoEstado  = APAGON;
        inicioApagon = millis();
      } else if (millis() - inicioApagon >= 200) {
        nuevoEstado = MODO_INVERSOR;
      } else {
        nuevoEstado = APAGON;
      }
    } else if (m.voltaje < vMin || m.voltaje > vMax) {
      nuevoEstado = RED_ANORMAL;
    } else {
      nuevoEstado = RED_NORMAL;
    }

    digitalWrite(PIN_RELE_TRANSFER, nuevoEstado != RED_NORMAL);
    digitalWrite(PIN_LED_RED,       nuevoEstado == RED_NORMAL);
    digitalWrite(PIN_LED_INVERSOR,  nuevoEstado == MODO_INVERSOR);
    digitalWrite(PIN_LED_ALARMA,    nuevoEstado == RED_ANORMAL ||
                                    nuevoEstado == APAGON);

    uint32_t pulsaciones;
    portENTER_CRITICAL(&muxBoton);
    pulsaciones = pulsacionesBoton;
    portEXIT_CRITICAL(&muxBoton);
    bool silenciar = (pulsaciones != ultimaPulsacionAtendida);
    if (silenciar) ultimaPulsacionAtendida = pulsaciones;

    if (xSemaphoreTake(mutexEstado, pdMS_TO_TICKS(100)) == pdTRUE) {
      uint32_t ahora = millis();
      uint32_t deltaMs = ahora - ultimoCalculo;
      ultimoCalculo = ahora;

      estado.voltaje    = m.voltaje;
      estado.corriente  = m.corriente;
      estado.potencia   = m.potencia;
      estado.energiaWh += m.potencia * (deltaMs / 3600000.0);
      estado.estado     = nuevoEstado;

      if (silenciar) estado.alarmaSilenciada = !estado.alarmaSilenciada;
      if (nuevoEstado == APAGON && estadoAnterior != APAGON) {
        estado.cortesDetectados++;
      }
      if (nuevoEstado == MODO_INVERSOR) estado.msEnInversor += deltaMs;

      bool sonar = (nuevoEstado != RED_NORMAL) && !estado.alarmaSilenciada;
      xSemaphoreGive(mutexEstado);

      if (sonar) tone(PIN_ZUMBADOR, 2000, 120);
      else       noTone(PIN_ZUMBADOR);
    }

    if (nuevoEstado != estadoAnterior) {
      Serial.printf("[CONTROL] %s  (%.1f V)\n",
                    NOMBRE_ESTADO[nuevoEstado], m.voltaje);
      xSemaphoreGive(semAlerta);     // wakes up the cloud task
      estadoAnterior = nuevoEstado;
    }
  }
}

// ---------------------------------------------------------------------------
// 8. TASK 3 — Local display         (Core 1, priority 1)
//    It keeps working even without internet. In a blackout the router
//    goes down too, so this is the only interface available.
// ---------------------------------------------------------------------------
void tareaPantalla(void *p) {
  TickType_t ultimoDespertar = xTaskGetTickCount();
  const char *corto[] = { "GRID OK ", "BAD V.  ", "BLACKOUT", "INVERTER" };

  for (;;) {
    EstadoSistema copia;
    if (xSemaphoreTake(mutexEstado, pdMS_TO_TICKS(200)) == pdTRUE) {
      copia = estado;
      xSemaphoreGive(mutexEstado);

      lcd.setCursor(0, 0);
      lcd.printf("%6.1fV %5.2fA ", copia.voltaje, copia.corriente);
      lcd.setCursor(0, 1);
      lcd.printf("%-8s C:%-2u  ", corto[copia.estado], copia.cortesDetectados);
    }
    vTaskDelayUntil(&ultimoDespertar, PERIODO_PANTALLA);
  }
}

// ---------------------------------------------------------------------------
// 9. TASK 4 — Arduino Cloud         (Core 0, priority 1)
//
//    This is the only task that touches the ArduinoIoTCloud library and the
//    cloud variables. ArduinoCloud.update() is called every 100 ms, which is
//    the rate Arduino recommends, and it can block for several seconds
//    during a reconnect without affecting anyone.
// ---------------------------------------------------------------------------
void tareaNube(void *p) {
  uint32_t ultimaPublicacion = 0;

  for (;;) {
    ArduinoCloud.update();          // <- the slow call, isolated here

    // The cloud variables are refreshed every second, or right away if the
    // control task raised the alert flag.
    bool porEvento = (xSemaphoreTake(semAlerta, 0) == pdTRUE);
    if (porEvento || millis() - ultimaPublicacion >= 1000) {
      ultimaPublicacion = millis();

      EstadoSistema copia;
      if (xSemaphoreTake(mutexEstado, pdMS_TO_TICKS(200)) == pdTRUE) {
        copia = estado;
        xSemaphoreGive(mutexEstado);

        // Assigning a cloud variable already marks it for syncing.
        voltaje           = copia.voltaje;
        corriente         = copia.corriente;
        potencia          = copia.potencia;
        energiaWh         = copia.energiaWh;
        estadoRed         = String(NOMBRE_ESTADO[copia.estado]);
        cortesDetectados  = (int)copia.cortesDetectados;
        minutosEnInversor = (int)(copia.msEnInversor / 60000);
        silenciarAlarma   = copia.alarmaSilenciada;
      }
    }

    vTaskDelay(pdMS_TO_TICKS(100));
  }
}

// ---------------------------------------------------------------------------
// 10. TASK 5 — Diagnostics         (Core 0, priority 0)
// ---------------------------------------------------------------------------
void tareaDiagnostico(void *p) {
  for (;;) {
    Serial.println(F("---- Free stack per task (words) ----"));
    Serial.printf("  Sampling : %u\n", uxTaskGetStackHighWaterMark(hMuestreo));
    Serial.printf("  Control  : %u\n", uxTaskGetStackHighWaterMark(hControl));
    Serial.printf("  Display  : %u\n", uxTaskGetStackHighWaterMark(hPantalla));
    Serial.printf("  Cloud    : %u\n", uxTaskGetStackHighWaterMark(hNube));
    Serial.printf("  Free heap: %u bytes\n", ESP.getFreeHeap());
    Serial.printf("  Connected to Arduino Cloud: %s\n",
                  ArduinoCloud.connected() ? "yes" : "no");
    vTaskDelay(pdMS_TO_TICKS(10000));
  }
}

// ---------------------------------------------------------------------------
// 11. setup()
// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  delay(1500);   // margin so the serial monitor catches the startup
  Serial.println(F("\n== SmartPower RD - Arduino Cloud - ITLA 2026-C-2 =="));

  pinMode(PIN_RELE_TRANSFER,  OUTPUT);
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
  lcd.print("SmartPower RD");
  lcd.setCursor(0, 1);
  lcd.print("Arduino Cloud");

  estado = {0, 0, 0, 0, RED_NORMAL, 0, 0, false};

  // Default threshold values. As soon as the device syncs
  // with the cloud, the dashboard can overwrite them.
  umbralMinimo = 100.0;
  umbralMaximo = 135.0;

  colaMuestras = xQueueCreate(10, sizeof(Muestra));
  mutexEstado  = xSemaphoreCreateMutex();
  semAlerta    = xSemaphoreCreateBinary();
  if (!colaMuestras || !mutexEstado || !semAlerta) {
    Serial.println(F("ERROR: could not create the FreeRTOS objects"));
    while (true) delay(1000);
  }

  // Connection to Arduino Cloud
  initProperties();
  ArduinoCloud.begin(ArduinoIoTPreferredConnection);
  setDebugMessageLevel(2);          // 0 = nothing, 4 = everything. 2 works well for class
  ArduinoCloud.printDebugInfo();

  xTaskCreatePinnedToCore(tareaMuestreo,    "Muestreo",    2048, NULL, 3, &hMuestreo, 1);
  xTaskCreatePinnedToCore(tareaControl,     "Control",     4096, NULL, 2, &hControl,  1);
  xTaskCreatePinnedToCore(tareaPantalla,    "Pantalla",    4096, NULL, 1, &hPantalla, 1);
  xTaskCreatePinnedToCore(tareaNube,        "Nube",       12288, NULL, 1, &hNube,     0);
  xTaskCreatePinnedToCore(tareaDiagnostico, "Diagnostico", 3072, NULL, 0, NULL,       0);

  delay(1500);
  lcd.clear();
}

// ---------------------------------------------------------------------------
// 12. Empty loop().
//     Note the difference from the official Arduino Cloud examples, which
//     put ArduinoCloud.update() here. In this project it cannot go in
//     loop(): it would share a thread with the electrical protection.
// ---------------------------------------------------------------------------
void loop() {
  vTaskDelay(pdMS_TO_TICKS(1000));
}
