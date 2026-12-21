/*
  ============================================================================
  EXAMPLE 5 of 5 - DISTRIBUTED PROGRAMMING: several nodes, one application
  ============================================================================
  Board: ESP32 DevKit (can be simulated in Wokwi)
  Author: Cristian Carrera - ITLA - AI and IoT 2026-C-2

  Examples 2, 3 and 4 split the work among TASKS on the same chip. Here the
  leap is made: the work is split among DIFFERENT MACHINES, which share no
  memory, share no clock and communicate only through messages over the
  network. That is distributed programming.

  THE TOPOLOGY
  ------------
      [Node 1: main panel]         --\
      [Node 2: air conditioner]    ----> (MQTT broker) --> [Python gateway]
      [Node 3: water pump]         --/                          |
                                                                v
                                                       Household total
                                                       + blackout detection

  Every node runs THIS SAME sketch; only the NODO_ID constant changes before
  compiling. None of them knows how many siblings it has: they publish to a
  topic and forget about it. That independence (loose coupling) is the whole
  point of the publish/subscribe pattern.

  THE THREE CLASSIC DISTRIBUTED PROBLEMS, AND HOW THEY ARE HANDLED HERE
  ---------------------------------------------------------------------
  1. PARTIAL FAILURE: a node can die without the others finding out.
     -> Solution: "Last Will and Testament" (LWT). When it connects, the node
        leaves the broker a farewell message. If the node disappears, the
        broker publishes it automatically. The gateway finds out.
  2. NO SHARED CLOCK: each board's millis() starts whenever it feels like it.
     -> Solution: each message carries its own sequence number and its local
        time; the global ordering is decided by the gateway, not the nodes.
  3. THE NETWORK FAILS: messages get lost.
     -> Solution: QoS and RETAINED messages, so a new subscriber immediately
        receives the last known state of each node.

  Local concurrency is kept too: one task measures and another publishes, so
  a WiFi outage does not stop the sampling.
  ============================================================================
*/

#include <WiFi.h>
#include <PubSubClient.h>

// ---------------------------------------------------------------------------
// >>> CHANGE THESE TWO LINES FOR EACH NODE BEFORE COMPILING <<<
// ---------------------------------------------------------------------------
#define NODO_ID     "nodo1-tablero"
#define NODO_CARGA  "Main panel"

#define WIFI_SSID   "Wokwi-GUEST"
#define WIFI_PASS   ""
#define WIFI_CANAL  6

#define MQTT_HOST   "test.mosquitto.org"
#define MQTT_PORT   1883

#define TOPICO_DATOS   "itla/smartpower-rd/nodos/" NODO_ID
#define TOPICO_ESTADO  "itla/smartpower-rd/estado/" NODO_ID
#define TOPICO_ORDENES "itla/smartpower-rd/ordenes"

const uint8_t PIN_SENSOR = 34;
const uint8_t PIN_LED    = 2;

WiFiClient   red;
PubSubClient mqtt(red);

QueueHandle_t colaEnvio = NULL;

struct Lectura {
  uint32_t secuencia;
  uint32_t msLocal;
  float    watts;
};

volatile bool cargaHabilitada = true;   // the gateway can switch the load off

// ---------------------------------------------------------------------------
// Callback: commands that ARRIVE from the gateway. A distributed node does not
// only talk; it also obeys. Load shedding is implemented here: if the
// inverter is on low battery, the gateway orders the non-essential loads
// off. The command words "apagar" (off) and "encender" (on) are part of the
// message protocol.
// ---------------------------------------------------------------------------
void alRecibirOrden(char *topico, byte *carga, unsigned int largo) {
  String mensaje;
  for (unsigned int i = 0; i < largo; i++) mensaje += (char)carga[i];

  Serial.printf("[COMMAND] %s -> %s\n", topico, mensaje.c_str());

  if (mensaje.indexOf("apagar") >= 0) cargaHabilitada = false;
  if (mensaje.indexOf("encender") >= 0) cargaHabilitada = true;
  digitalWrite(PIN_LED, cargaHabilitada);
}

// ---------------------------------------------------------------------------
// TASK A - Local measurement. It never stops, even if there is no network.
// It is the guarantee that a connectivity problem does not become an
// electrical safety problem.
// ---------------------------------------------------------------------------
void tareaMedicion(void *p) {
  TickType_t ultimo = xTaskGetTickCount();
  uint32_t secuencia = 0;

  for (;;) {
    Lectura l;
    l.secuencia = ++secuencia;
    l.msLocal   = millis();
    l.watts     = cargaHabilitada
                    ? (analogRead(PIN_SENSOR) / 4095.0) * 1800.0
                    : 0.0;

    // If the queue is full (the network has been down for a while) the oldest
    // sample is dropped: in telemetry, new data is always worth more than old.
    if (xQueueSend(colaEnvio, &l, 0) != pdTRUE) {
      Lectura vieja;
      xQueueReceive(colaEnvio, &vieja, 0);
      xQueueSend(colaEnvio, &l, 0);
      Serial.println(F("[MEASURE] Queue full: the oldest sample was dropped"));
    }

    vTaskDelayUntil(&ultimo, pdMS_TO_TICKS(2000));
  }
}

// ---------------------------------------------------------------------------
// TASK B - Transport. Reconnects, publishes and listens for commands.
// It lives on Core 0 next to the WiFi stack.
// ---------------------------------------------------------------------------
void tareaTransporte(void *p) {
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(alRecibirOrden);
  WiFi.begin(WIFI_SSID, WIFI_PASS, WIFI_CANAL);

  for (;;) {
    if (WiFi.status() != WL_CONNECTED) {
      Serial.println(F("[NET] Reconnecting WiFi..."));
      WiFi.begin(WIFI_SSID, WIFI_PASS, WIFI_CANAL);
      vTaskDelay(pdMS_TO_TICKS(1000));
      continue;
    }

    if (!mqtt.connected()) {
      Serial.println(F("[NET] Connecting to the broker..."));
      // Last will (LWT): if this node goes down, the broker will publish
      // "offline" on the state topic by itself, with the retained flag set.
      bool ok = mqtt.connect(NODO_ID, NULL, NULL,
                             TOPICO_ESTADO, 1, true, "offline");
      if (ok) {
        mqtt.publish(TOPICO_ESTADO, "online", true);   // retained
        mqtt.subscribe(TOPICO_ORDENES);
        Serial.println(F("[NET] Connected. Subscribed to commands."));
      } else {
        vTaskDelay(pdMS_TO_TICKS(2000));
        continue;
      }
    }

    mqtt.loop();   // handles incoming messages

    Lectura l;
    if (xQueueReceive(colaEnvio, &l, pdMS_TO_TICKS(500)) == pdTRUE) {
      char json[192];
      snprintf(json, sizeof(json),
               "{\"nodo\":\"%s\",\"carga\":\"%s\",\"seq\":%u,"
               "\"ms\":%u,\"w\":%.1f,\"activa\":%s}",
               NODO_ID, NODO_CARGA, l.secuencia, l.msLocal, l.watts,
               cargaHabilitada ? "true" : "false");
      mqtt.publish(TOPICO_DATOS, json);
      Serial.printf("[SEND] %s\n", json);
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(300);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, HIGH);

  Serial.printf("\nEXAMPLE 5 - Distributed node \"%s\" (%s)\n",
                NODO_ID, NODO_CARGA);

  colaEnvio = xQueueCreate(20, sizeof(Lectura));
  if (!colaEnvio) {
    Serial.println(F("ERROR: could not create the queue"));
    while (true) delay(1000);
  }

  xTaskCreatePinnedToCore(tareaMedicion,   "Medicion",   3072, NULL, 3, NULL, 1);
  xTaskCreatePinnedToCore(tareaTransporte, "Transporte", 8192, NULL, 1, NULL, 0);
}

void loop() {
  vTaskDelay(pdMS_TO_TICKS(1000));
}
