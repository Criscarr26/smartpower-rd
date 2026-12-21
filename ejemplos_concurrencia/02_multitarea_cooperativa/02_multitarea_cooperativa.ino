/*
  ============================================================================
  EXAMPLE 2 of 5 - COOPERATIVE MULTITASKING with millis() (no operating system)
  ============================================================================
  Board: Arduino UNO (works the same in Wokwi)
  Author: Cristian Carrera - ITLA - AI and IoT 2026-C-2

  The same three duties as Example 1, but now no function blocks. Each
  "task" is a state machine that asks itself "is it my turn yet?" using
  millis(), does its work in microseconds and HANDS control back.

  This is REAL CONCURRENCY on a single core: the three tasks make progress
  interleaved. It is not PARALLELISM, because at any physical instant only
  one instruction is running; they simply take turns so fast that to the
  outside world they look simultaneous.

  It is called COOPERATIVE because nobody can preempt a task: if one of them
  misbehaves and takes 2 seconds, it freezes all the others. Cooperation
  depends on the programmer's discipline, not on the hardware. That is its
  limitation, and it is exactly what Example 3 solves.

  WHAT TO WATCH IN THE DEMO
  -------------------------
  The button responds INSTANTLY to a 50 ms tap.
  The alive LED keeps its exact 1000 ms period even though the buzzer is
  working at a different rhythm (300 ms).
  The serial monitor shows how many times per second the loop runs: tens of
  thousands. That number is the system's "reaction budget".
  ============================================================================
*/

const int LED_VIDA   = 13;
const int ZUMBADOR   = 8;
const int BOTON      = 2;
const int LED_ALERTA = 12;

// --- Private state of each task (the equivalent of the local variables that,
//     in a system with threads, would live on each thread's stack) ----------
unsigned long tLedVida    = 0;   bool ledVidaEncendido = false;
unsigned long tZumbador   = 0;   bool zumbadorSonando  = false;
unsigned long tEstadistica = 0;
unsigned long vueltasLoop = 0;

const unsigned long PERIODO_LED      = 500;   // half cycle -> 1 Hz
const unsigned long PERIODO_ZUMBADOR = 150;   // half cycle -> 3.3 Hz
const unsigned long PERIODO_REPORTE  = 1000;

// ---------------------------------------------------------------------------
// Task A: "system alive" LED. Never blocks.
// ---------------------------------------------------------------------------
void tareaLedVida(unsigned long ahora) {
  if (ahora - tLedVida < PERIODO_LED) return;   // not my turn yet
  tLedVida = ahora;
  ledVidaEncendido = !ledVidaEncendido;
  digitalWrite(LED_VIDA, ledVidaEncendido);
}

// ---------------------------------------------------------------------------
// Task B: intermittent beep, with a rhythm INDEPENDENT of the LED.
// ---------------------------------------------------------------------------
void tareaZumbador(unsigned long ahora) {
  if (ahora - tZumbador < PERIODO_ZUMBADOR) return;
  tZumbador = ahora;
  zumbadorSonando = !zumbadorSonando;
  if (zumbadorSonando) tone(ZUMBADOR, 1000);
  else                 noTone(ZUMBADOR);
}

// ---------------------------------------------------------------------------
// Task C: emergency button. With no blocking, it is checked thousands of
// times per second, so no tap slips through.
// ---------------------------------------------------------------------------
void tareaBoton(unsigned long ahora) {
  static bool estadoAnterior = HIGH;
  static unsigned long tRebote = 0;

  bool lectura = digitalRead(BOTON);
  if (lectura == estadoAnterior) return;
  if (ahora - tRebote < 30) return;             // non-blocking debounce
  tRebote = ahora;
  estadoAnterior = lectura;

  if (lectura == LOW) {
    digitalWrite(LED_ALERTA, !digitalRead(LED_ALERTA));
    Serial.print(F(">>> Button detected at t = "));
    Serial.print(ahora);
    Serial.println(F(" ms"));
  }
}

// ---------------------------------------------------------------------------
// Task D: telemetry. Measures how many passes of loop() fit in one second.
// ---------------------------------------------------------------------------
void tareaEstadistica(unsigned long ahora) {
  if (ahora - tEstadistica < PERIODO_REPORTE) return;
  tEstadistica = ahora;
  Serial.print(F("loop() passes in the last second: "));
  Serial.println(vueltasLoop);
  vueltasLoop = 0;
}

void setup() {
  Serial.begin(9600);
  pinMode(LED_VIDA,   OUTPUT);
  pinMode(ZUMBADOR,   OUTPUT);
  pinMode(LED_ALERTA, OUTPUT);
  pinMode(BOTON,      INPUT_PULLUP);
  Serial.println(F("EXAMPLE 2 - Cooperative multitasking with millis()"));
}

// ---------------------------------------------------------------------------
// loop() becomes a cooperative SCHEDULER: it offers the CPU to each task,
// one after another, thousands of times per second.
// ---------------------------------------------------------------------------
void loop() {
  unsigned long ahora = millis();
  vueltasLoop++;

  tareaLedVida(ahora);
  tareaZumbador(ahora);
  tareaBoton(ahora);
  tareaEstadistica(ahora);

  // Golden rule of this model: there can NOT be a single delay() here.
}
