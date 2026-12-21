/*
  arduino_secrets.h — Device credentials for Arduino Cloud.

  Arduino Cloud generates these three values when the device is linked:

    SECRET_DEVICE_KEY     Shown ONLY ONCE, when the device is created.
                          Write it down at that moment: it cannot be looked
                          up again later, and the device would have to be
                          created again.
    SECRET_SSID           Name of the home WiFi network (2.4 GHz; the ESP32
                          does not connect to 5 GHz networks).
    SECRET_OPTIONAL_PASS  Password for that network.

  The real values must NOT be pushed to a public repository; this copy only
  holds placeholders.
*/

#ifndef ARDUINO_SECRETS_H
#define ARDUINO_SECRETS_H

#define SECRET_DEVICE_KEY     "PASTE-THE-DEVICE-SECRET-KEY-HERE"
#define SECRET_SSID           "YOUR-WIFI-NETWORK-NAME"
#define SECRET_OPTIONAL_PASS  "YOUR-WIFI-PASSWORD"

#endif  // ARDUINO_SECRETS_H
