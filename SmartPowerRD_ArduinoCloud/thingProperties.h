/*
  ============================================================================
  thingProperties.h — Declaration of the "Thing" cloud variables
  ============================================================================
  Project    : SmartPower RD
  Student    : Cristian Carrera - ITLA
  Course     : AI and IoT 2026-C-2 - Prof. Luis Bessewell Feliz
  ----------------------------------------------------------------------------
  Arduino Cloud generates this file automatically from the variables declared
  in the web panel. It is included here written by hand for two reasons: so
  the project can be read in full without logging into the platform, and to
  document why each variable has the update policy it has.

  ----------------------------------------------------------------------------
  WHY THE UPDATE POLICY MATTERS
  ----------------------------------------------------------------------------
  Each variable can be published ON_CHANGE (when it changes by more than a
  delta) or every N seconds. Getting this wrong is the easiest way to use up
  the free plan's quota and flood the network:

    - Quantities that change all the time (voltage, current) are sent
      ON_CHANGE with a dead band, so measurement noise is not published.
    - The grid state is sent ON_CHANGE with no dead band: it is the critical
      data point and every transition must arrive.
    - The running totals (energy, outages) are sent every 30 s: they are not
      urgent.
    - The thresholds and the mute switch are READWRITE: the user changes them
      from the dashboard and the device obeys.

  ----------------------------------------------------------------------------
  HOW TO DECLARE THEM IN THE ARDUINO CLOUD PANEL
  ----------------------------------------------------------------------------
  In the Thing, "ADD VARIABLE" button, with these exact types:

    voltaje            float    Read Only    On change  (delta 0.5)
    corriente          float    Read Only    On change  (delta 0.1)
    potencia           float    Read Only    On change  (delta 10)
    energiaWh          float    Read Only    Periodic 30 s
    estadoRed          String   Read Only    On change
    cortesDetectados   int      Read Only    Periodic 30 s
    minutosEnInversor  int      Read Only    Periodic 30 s
    silenciarAlarma    bool     Read & Write On change
    umbralMinimo       float    Read & Write On change
    umbralMaximo       float    Read & Write On change
  ============================================================================
*/
#define THING_PROPERTIES_H

#include <ArduinoIoTCloud.h>
#include <Arduino_ConnectionHandler.h>
#include "arduino_secrets.h"

// ---------------------------------------------------------------------------
// Device identity. DEVICE_LOGIN_NAME is the "Device ID" shown
// in the Devices tab of Arduino Cloud (UUID format).
// ---------------------------------------------------------------------------
const char DEVICE_LOGIN_NAME[] = "PASTE-THE-DEVICE-ID-HERE";
const char DEVICE_KEY[]        = SECRET_DEVICE_KEY;
const char SSID[]              = SECRET_SSID;
const char PASS[]              = SECRET_OPTIONAL_PASS;

// ---------------------------------------------------------------------------
// Cloud variables. They are normal C++ variables: the sketch assigns them a
// value and the library takes care of syncing them with the web dashboard.
// ---------------------------------------------------------------------------
float  voltaje;
float  corriente;
float  potencia;
float  energiaWh;
String estadoRed;
int    cortesDetectados;
int    minutosEnInversor;

// These three travel both ways: the dashboard can write them.
bool   silenciarAlarma;
float  umbralMinimo;
float  umbralMaximo;

// Callbacks the library invokes when the dashboard changes a variable.
// They are defined in the main sketch.
void onSilenciarAlarmaChange();
void onUmbralMinimoChange();
void onUmbralMaximoChange();

// ---------------------------------------------------------------------------
void initProperties() {
  ArduinoCloud.setBoardId(DEVICE_LOGIN_NAME);
  ArduinoCloud.setSecretDeviceKey(DEVICE_KEY);

  // Read only: the device reports, the dashboard shows.
  ArduinoCloud.addProperty(voltaje,           READ, ON_CHANGE, NULL, 0.5);
  ArduinoCloud.addProperty(corriente,         READ, ON_CHANGE, NULL, 0.1);
  ArduinoCloud.addProperty(potencia,          READ, ON_CHANGE, NULL, 10.0);
  ArduinoCloud.addProperty(energiaWh,         READ, 30 * SECONDS);
  ArduinoCloud.addProperty(estadoRed,         READ, ON_CHANGE);
  ArduinoCloud.addProperty(cortesDetectados,  READ, 30 * SECONDS);
  ArduinoCloud.addProperty(minutosEnInversor, READ, 30 * SECONDS);

  // Read and write: the dashboard commands, the device obeys.
  ArduinoCloud.addProperty(silenciarAlarma, READWRITE, ON_CHANGE, onSilenciarAlarmaChange);
  ArduinoCloud.addProperty(umbralMinimo,    READWRITE, ON_CHANGE, onUmbralMinimoChange);
  ArduinoCloud.addProperty(umbralMaximo,    READWRITE, ON_CHANGE, onUmbralMaximoChange);
}

// WiFi connection handler. For a board with a SIM or Ethernet it would be swapped
// for GSMConnectionHandler or EthernetConnectionHandler without touching anything else.
WiFiConnectionHandler ArduinoIoTPreferredConnection(SSID, PASS);

#endif  // THING_PROPERTIES_H
