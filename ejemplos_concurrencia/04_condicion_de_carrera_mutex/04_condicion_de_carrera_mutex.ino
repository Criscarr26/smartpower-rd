/*
  ============================================================================
  EXAMPLE 4 of 5 - A RACE CONDITION AND ITS CURE: THE MUTEX
  ============================================================================
  Board: ESP32 DevKit (can be simulated in Wokwi)
  Author: Cristian Carrera - ITLA - AI and IoT 2026-C-2

  The costliest bug in concurrent programming is not the program crashing:
  it is the program returning a wrong number without warning. This sketch
  reproduces it and then fixes it, in the same run, so the two can be compared.

  THE SCENARIO (taken from the SmartPower RD project)
  ---------------------------------------------------
  Two consumption sensors, one per circuit in the house, add energy to the
  same shared total "energiaTotal". Each one adds 1.0 Wh, a thousand times.
  The correct result is, obviously, 2000.0 Wh.

  WHY IT FAILS
  ------------
  The line "energiaTotal += 1.0" is NOT an atomic operation. The compiler
  turns it into three machine steps:

        1. READ   energiaTotal  ->  register
        2. ADD    1.0           to the register
        3. WRITE  the register  ->  energiaTotal

  If the scheduler preempts task A between step 1 and step 3 (or if task B
  runs literally at the same time on the other core), both read the SAME
  old value and both write the same new value. One of the two additions is
  lost forever. This is called a "lost update".

  THE CURE
  --------
  A MUTEX (mutual exclusion) turns those three steps into an indivisible
  CRITICAL SECTION: whoever takes it is the only one who can touch the
  variable, and the others wait their turn.

  WHAT TO WATCH IN THE DEMO
  -------------------------
  Phase 1 (no mutex): the printed total is LESS than 2000 and changes on
  every run. That instability is the unmistakable signature of a race
  condition.
  Phase 2 (with mutex): the total is exactly 2000.00, every time.
  ============================================================================
*/

const uint32_t SUMAS_POR_TAREA = 1000;

volatile double   energiaTotal = 0.0;   // the contested shared resource
SemaphoreHandle_t mutexEnergia = NULL;  // the lock
SemaphoreHandle_t semFinalizado = NULL; // counting semaphore: signals "I am done"
bool              usarMutex = false;    // switch between the two phases

// ---------------------------------------------------------------------------
// Worker task. TWO identical instances are created, one on each core.
// ---------------------------------------------------------------------------
void tareaSensor(void *nombre) {
  for (uint32_t i = 0; i < SUMAS_POR_TAREA; i++) {

    if (usarMutex) {
      // ---------- PROTECTED CRITICAL SECTION ----------
      xSemaphoreTake(mutexEnergia, portMAX_DELAY);
      double copia = energiaTotal;   // 1. read
      copia = copia + 1.0;           // 2. add
      delayMicroseconds(1);          //    (widens the window on purpose)
      energiaTotal = copia;          // 3. write
      xSemaphoreGive(mutexEnergia);
      // -----------------------------------------------
    } else {
      // ---------- THE SAME SECTION, UNPROTECTED ----------
      double copia = energiaTotal;   // 1. read
      copia = copia + 1.0;           // 2. add
      delayMicroseconds(1);          //    this is where the other core sneaks in
      energiaTotal = copia;          // 3. write
      // ----------------------------------------------------
    }
  }

  Serial.printf("   Task %s finished (Core %d)\n",
                (const char *)nombre, xPortGetCoreID());

  xSemaphoreGive(semFinalizado);     // notifies the coordinator
  vTaskDelete(NULL);                 // the task destroys itself
}

// ---------------------------------------------------------------------------
// Launches the two tasks, waits for both to finish (a synchronization barrier
// built with a counting semaphore) and reports the result.
// ---------------------------------------------------------------------------
void ejecutarPrueba(const char *titulo, bool conMutex) {
  Serial.printf("\n=== %s ===\n", titulo);

  energiaTotal = 0.0;
  usarMutex    = conMutex;

  static const char *nA = "SensorA";
  static const char *nB = "SensorB";
  xTaskCreatePinnedToCore(tareaSensor, "SensorA", 3072, (void *)nA, 2, NULL, 0);
  xTaskCreatePinnedToCore(tareaSensor, "SensorB", 3072, (void *)nB, 2, NULL, 1);

  // BARRIER: it does not continue until both "I am done" signals are collected.
  xSemaphoreTake(semFinalizado, portMAX_DELAY);
  xSemaphoreTake(semFinalizado, portMAX_DELAY);

  double esperado = 2.0 * SUMAS_POR_TAREA;
  Serial.printf("   Expected : %.2f Wh\n", esperado);
  Serial.printf("   Got      : %.2f Wh\n", (double)energiaTotal);
  Serial.printf("   LOST     : %.2f Wh  (%.1f %% of the additions vanished)\n",
                esperado - energiaTotal,
                100.0 * (esperado - energiaTotal) / esperado);
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println(F("\nEXAMPLE 4 - Race condition and mutex"));

  mutexEnergia  = xSemaphoreCreateMutex();
  semFinalizado = xSemaphoreCreateCounting(2, 0);

  ejecutarPrueba("PHASE 1: NO mutex  (the silent bug)", false);
  delay(1000);
  ejecutarPrueba("PHASE 2: WITH mutex  (the fix)",      true);

  Serial.println(F("\nConclusion: the same code, with and without a lock, gives"));
  Serial.println(F("different results. The bug is not in the formula:"));
  Serial.println(F("it is in the SIMULTANEOUS ACCESS to the shared data."));
}

void loop() {
  vTaskDelay(pdMS_TO_TICKS(5000));
}
