/*
  ============================================================================
  EXAMPLE 1 of 5 - THE PROBLEM: blocking sequential programming
  ============================================================================
  Board: Arduino UNO (works the same in Wokwi)
  Author: Cristian Carrera - ITLA - AI and IoT 2026-C-2

  This sketch is NOT the solution: it demonstrates the problem that
  concurrency comes to solve. The program is asked to do three things:

     A) Blink a "system alive" LED every 1000 ms
     B) Play an alert beep every 300 ms
     C) Read an emergency button and respond instantly

  Written with delay(), the microcontroller is STUCK inside each delay(): it
  runs nothing else, not even a look at the button. The result is that the
  button only "works" if it is held down for more than 1.3 seconds, and the
  timing of A and B contaminates each other.

  WHAT TO WATCH IN THE DEMO
  -------------------------
  Press the button quickly (a short tap): the program IGNORES it.
  The serial monitor prints the real time between cycles, and you will see
  it is never 1000 ms but ~1300 ms, because the delay() calls ADD UP.
  ============================================================================
*/

const int LED_VIDA   = 13;
const int ZUMBADOR   = 8;
const int BOTON      = 2;
const int LED_ALERTA = 12;

unsigned long cicloAnterior = 0;

void setup() {
  Serial.begin(9600);
  pinMode(LED_VIDA,   OUTPUT);
  pinMode(ZUMBADOR,   OUTPUT);
  pinMode(LED_ALERTA, OUTPUT);
  pinMode(BOTON,      INPUT_PULLUP);
  Serial.println(F("EXAMPLE 1 - Blocking sequential (the problem)"));
}

void loop() {
  unsigned long ahora = millis();
  Serial.print(F("Cycle. Real elapsed time: "));
  Serial.print(ahora - cicloAnterior);
  Serial.println(F(" ms  (should be 1000)"));
  cicloAnterior = ahora;

  // --- Task A: blink the alive LED ------------------------------------------
  digitalWrite(LED_VIDA, HIGH);
  delay(500);              // <-- THE CPU FREEZES HERE FOR 500 ms
  digitalWrite(LED_VIDA, LOW);
  delay(500);              // <-- AND ANOTHER 500 ms HERE

  // --- Task B: alert beep ---------------------------------------------------
  tone(ZUMBADOR, 1000);
  delay(150);              // <-- AND 150 ms MORE HERE
  noTone(ZUMBADOR);
  delay(150);              // <-- AND 150 ms MORE HERE

  // --- Task C: read the emergency button ------------------------------------
  // This is the only moment, in 1300 ms, when the program looks at the button.
  // Chance of catching a 100 ms tap: practically zero.
  if (digitalRead(BOTON) == LOW) {
    digitalWrite(LED_ALERTA, HIGH);
    Serial.println(F(">>> Button detected (almost never happens)"));
  } else {
    digitalWrite(LED_ALERTA, LOW);
  }
}
