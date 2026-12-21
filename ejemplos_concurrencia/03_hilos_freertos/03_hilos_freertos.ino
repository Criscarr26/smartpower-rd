/*
  ============================================================================
  EXAMPLE 3 of 5 - REAL THREADS AND PARALLELISM WITH TWO CORES (FreeRTOS/ESP32)
  ============================================================================
  Board: ESP32 DevKit (can be simulated in Wokwi)
  Author: Cristian Carrera - ITLA - AI and IoT 2026-C-2

  This shows the TWO separate ideas people often mix up:

  (a) PREEMPTIVE CONCURRENCY (preemptive multitasking)
      Two tasks share Core 1. One of them, "tareaTragona" (the CPU hog), is
      written on purpose with a 3-second delay() and heavy calculations.
      In the cooperative model of Example 2 that would have frozen
      everything. Here NOTHING happens: when tareaTragona sleeps or uses up
      its turn, the scheduler PREEMPTS it and hands the CPU to the real-time
      task. The heartbeat LED stays spot-on at 1 Hz.

  (b) TRUE PARALLELISM
      The ESP32 has two physical cores. The two twin counter tasks run AT THE
      SAME TIME, each one on its own core. Both count as fast as they can for
      1 second and print their result along with xPortGetCoreID(). That both
      advance simultaneously is the proof that this is no longer "taking
      turns quickly": it is running at the same time.

  WHAT TO WATCH IN THE DEMO
  -------------------------
  1. The heartbeat LED never changes, not even during the hog task's 3 s.
     Compare with Example 1.
  2. The serial monitor prints "Core 0" and "Core 1" interleaved, with their
     counters growing in parallel.
  3. Priority rules: with the heartbeat task's priority above the hog's,
     the latency stays below 1 ms.
  ============================================================================
*/

const int LED_LATIDO = 2;    // ESP32 DevKit built-in LED

// ---------------------------------------------------------------------------
// REAL-TIME TASK - HIGH priority (3)
// It must turn the LED on/off with an exact period. vTaskDelayUntil is used
// (not vTaskDelay) because it makes up for the time the task took to run
// and avoids cumulative clock drift.
// ---------------------------------------------------------------------------
void tareaLatido(void *p) {
  TickType_t ultimoDespertar = xTaskGetTickCount();
  bool encendido = false;
  uint32_t pulsos = 0;
  uint32_t t0 = millis();

  for (;;) {
    encendido = !encendido;
    digitalWrite(LED_LATIDO, encendido);

    if (++pulsos % 20 == 0) {   // every 10 s it reports its accuracy
      uint32_t transcurrido = millis() - t0;
      uint32_t esperado     = (pulsos - 1) * 500;   // the 1st pulse happens at t=0
      Serial.printf("[HEARTBT] %u pulses in %u ms  -> drift: %d ms\n",
                    pulsos, transcurrido, (int)transcurrido - (int)esperado);
    }
    vTaskDelayUntil(&ultimoDespertar, pdMS_TO_TICKS(500));
  }
}

// ---------------------------------------------------------------------------
// "HOG" TASK - LOW priority (1), on the SAME core as the heartbeat
// It simulates a badly written routine: it blocks for 3 seconds and also
// burns CPU. The goal is to prove the scheduler preempts it without mercy.
// ---------------------------------------------------------------------------
void tareaTragona(void *p) {
  for (;;) {
    Serial.println(F("[HOG    ] Starting a 3-second block..."));
    delay(3000);   // in FreeRTOS, delay() yields the CPU: the task is suspended

    Serial.println(F("[HOG    ] Now burning CPU without yielding (2 s)..."));
    uint32_t fin = millis() + 2000;
    volatile double basura = 0;
    while (millis() < fin) basura += 1.0 / (millis() + 1.0);

    Serial.printf("[HOG    ] Done. (the LED never stopped) %.3f\n",
                  (double)basura);
  }
}

// ---------------------------------------------------------------------------
// PAIR OF TWIN TASKS - one pinned to each physical core.
// They show PARALLELISM: the two counters advance at the same instant.
// ---------------------------------------------------------------------------
void tareaContadoraParalela(void *parametroNombre) {
  const char *nombre = (const char *)parametroNombre;

  for (;;) {
    uint32_t cuenta = 0;
    uint32_t fin = millis() + 1000;
    while (millis() < fin) cuenta++;

    Serial.printf("[%s] running on Core %d -> %u iterations in 1 s\n",
                  nombre, xPortGetCoreID(), cuenta);
    vTaskDelay(pdMS_TO_TICKS(1500));
  }
}

void setup() {
  Serial.begin(115200);
  delay(300);
  pinMode(LED_LATIDO, OUTPUT);

  Serial.println(F("\nEXAMPLE 3 - Preemptive FreeRTOS threads and two cores"));
  Serial.printf("Scheduler tick rate: %d Hz\n",
                configTICK_RATE_HZ);
  Serial.printf("setup() is running on Core %d\n\n",
                xPortGetCoreID());

  // (a) Preemptive concurrency: both share Core 1.
  //                       function      name       stack param prio handle core
  xTaskCreatePinnedToCore(tareaLatido,  "Latido",  2048, NULL, 3, NULL, 1);
  xTaskCreatePinnedToCore(tareaTragona, "Tragona", 4096, NULL, 1, NULL, 1);

  // (b) True parallelism: one task pinned to each physical core.
  static const char *n0 = "PAR-A";
  static const char *n1 = "PAR-B";
  xTaskCreatePinnedToCore(tareaContadoraParalela, "ParA", 2048, (void *)n0, 2, NULL, 0);
  xTaskCreatePinnedToCore(tareaContadoraParalela, "ParB", 2048, (void *)n1, 2, NULL, 1);
}

void loop() {
  vTaskDelay(pdMS_TO_TICKS(1000));
}
