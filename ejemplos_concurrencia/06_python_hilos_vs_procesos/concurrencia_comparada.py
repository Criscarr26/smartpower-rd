"""
================================================================================
EXAMPLE 6 - CONCURRENCY vs PARALLELISM, MEASURED WITH A STOPWATCH (Python)
================================================================================
Course    : Artificial Intelligence and Internet of Things (2026-C-2)
Professor : Luis Bessewell Feliz
Student   : Cristian Carrera - ITLA

The Arduino examples show the concepts on a microcontroller. This one shows
them "in a general programming sense", on a PC, and above all it MEASURES
them: the conclusion is not an opinion, it is seconds.

THE THESIS BEING TESTED
-----------------------
There is no single "fast way" to write concurrent code. The right tool
depends on where the time is lost:

  * If the task waits (network, disk, a sensor) -> it is a WAITING problem.
    THREADS (or asyncio) win, because while one waits the others make progress.
  * If the task computes -> it is a CPU problem.
    In CPython threads do NOT help because of the GIL (Global Interpreter Lock),
    which lets only one thread run bytecode at a time. You have to use
    PROCESSES, each of which has its own interpreter and its own GIL.

Applied to the SmartPower RD project: reading ten sensors over the network is
a WAITING problem (threads); retraining the model that predicts consumption
is a CPU problem (processes).

RUNNING
-------
    python concurrencia_comparada.py

Nothing needs to be installed: only the standard library.
================================================================================
"""

import asyncio
import math
import multiprocessing as mp
import os
import threading
import time
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor

TAREAS = 8


# =============================================================================
# PART 1 - WAIT-BOUND work (I/O bound)
# Simulates querying 8 remote sensors; each query takes 0.5 s of network time.
# =============================================================================
def leer_sensor_remoto(indice: int) -> float:
    time.sleep(0.5)                 # here the thread RELEASES the GIL
    return 110.0 + indice


async def leer_sensor_async(indice: int) -> float:
    await asyncio.sleep(0.5)        # here the coroutine yields control
    return 110.0 + indice


# =============================================================================
# PART 2 - CPU-BOUND work
# Simulates computing the RMS value over a large window of samples.
# =============================================================================
MUESTRAS_RMS = 4_000_000


def calcular_rms(semilla: int) -> float:
    total = 0.0
    for i in range(1, MUESTRAS_RMS):
        total += math.sin(i * 0.001 + semilla) ** 2
    return math.sqrt(total / MUESTRAS_RMS)


# =============================================================================
# Measurement helpers
# =============================================================================
def cronometrar(etiqueta: str, funcion) -> float:
    inicio = time.perf_counter()
    funcion()
    transcurrido = time.perf_counter() - inicio
    print(f"  {etiqueta:<42} {transcurrido:7.2f} s")
    return transcurrido


def demostrar_espera():
    print("\n" + "=" * 62)
    print("PART 1 - 8 remote sensor readings (0.5 s wait each)")
    print("=" * 62)

    t_sec = cronometrar(
        "Sequential (one sensor after another)",
        lambda: [leer_sensor_remoto(i) for i in range(TAREAS)],
    )

    def con_hilos():
        with ThreadPoolExecutor(max_workers=TAREAS) as pool:
            list(pool.map(leer_sensor_remoto, range(TAREAS)))

    t_hil = cronometrar("With 8 THREADS (concurrency)", con_hilos)

    def con_asyncio():
        async def principal():
            await asyncio.gather(*(leer_sensor_async(i) for i in range(TAREAS)))
        asyncio.run(principal())

    t_asy = cronometrar("With ASYNCIO (concurrency, 1 thread only)", con_asyncio)

    print(f"\n  Speed-up with threads   : {t_sec / t_hil:5.2f} x")
    print(f"  Speed-up with asyncio   : {t_sec / t_asy:5.2f} x")
    print("  Takeaway: when the bottleneck is WAITING, eight tasks fit in")
    print("  the time of one. And asyncio does it without creating a single")
    print("  extra thread: concurrency does not need threads.")


def demostrar_calculo():
    print("\n" + "=" * 62)
    print(f"PART 2 - 8 RMS calculations (pure CPU) on {os.cpu_count()} cores")
    print("=" * 62)

    t_sec = cronometrar(
        "Sequential",
        lambda: [calcular_rms(i) for i in range(TAREAS)],
    )

    def con_hilos():
        with ThreadPoolExecutor(max_workers=TAREAS) as pool:
            list(pool.map(calcular_rms, range(TAREAS)))

    t_hil = cronometrar("With 8 THREADS (held back by the GIL)", con_hilos)

    def con_procesos():
        with ProcessPoolExecutor(max_workers=os.cpu_count()) as pool:
            list(pool.map(calcular_rms, range(TAREAS)))

    t_pro = cronometrar("With PROCESSES (real parallelism)", con_procesos)

    print(f"\n  Speed-up with threads    : {t_sec / t_hil:5.2f} x")
    print(f"  Speed-up with processes  : {t_sec / t_pro:5.2f} x")
    print(f"  Processes are {t_hil / t_pro:.1f} times faster than threads.")
    print("  Takeaway: threads speed nothing up because the GIL only lets")
    print("  one of them run bytecode at a time. Processes do, because each")
    print("  one is an independent interpreter on a different core.")
    print("  That is exactly the price of confusing CONCURRENCY")
    print("  (organizing tasks) with PARALLELISM (running them at once).")


# =============================================================================
# PART 3 - The race condition from Example 4, now in Python
# =============================================================================
def demostrar_carrera():
    print("\n" + "=" * 62)
    print("PART 3 - Race condition and Lock (Example 4, in Python)")
    print("=" * 62)

    VUELTAS = 50_000
    HILOS = 4

    # CPython's GIL switches threads every 5 ms. With such a short loop, the
    # race EXISTS but almost never falls inside that window, and the result
    # comes out right "by luck". The time.sleep(0) forces the GIL to be given
    # up right between the READ and the WRITE, which is exactly what the
    # delayMicroseconds(1) in Example 4 does on the ESP32.
    # This does not invent the bug: it only exposes it in a repeatable way.

    def sumar_sin_proteger(estado):
        for _ in range(VUELTAS):
            copia = estado["total"]      # 1. read
            time.sleep(0)                #    <-- another thread gets in here
            estado["total"] = copia + 1  # 2. write (with a stale value)

    def sumar_con_lock(estado, lock):
        for _ in range(VUELTAS):
            with lock:                   # nobody else can get in until we leave
                copia = estado["total"]
                time.sleep(0)
                estado["total"] = copia + 1

    esperado = HILOS * VUELTAS

    estado = {"total": 0}
    hilos = [threading.Thread(target=sumar_sin_proteger, args=(estado,))
             for _ in range(HILOS)]
    for h in hilos: h.start()
    for h in hilos: h.join()
    sin_lock = estado["total"]

    estado = {"total": 0}
    lock = threading.Lock()
    hilos = [threading.Thread(target=sumar_con_lock, args=(estado, lock))
             for _ in range(HILOS)]
    for h in hilos: h.start()
    for h in hilos: h.join()
    con_lock = estado["total"]

    print(f"  Expected                : {esperado:,}")
    print(f"  No Lock ({HILOS} threads)     : {sin_lock:,}"
          f"   -> lost: {esperado - sin_lock:,}"
          f"  ({100 * (esperado - sin_lock) / esperado:.1f} %)")
    print(f"  With Lock ({HILOS} threads)   : {con_lock:,}"
          f"   -> lost: {esperado - con_lock:,}"
          f"  ({100 * (esperado - con_lock) / esperado:.1f} %)")
    print("\n  The same algorithm, the same data, the same machine.")
    print("  The only thing that changes is the lock. A concurrency bug that")
    print("  does NOT show up in one run is still there: that is why they are")
    print("  not fixed by 'trying it', they are fixed by protecting the data.")


if __name__ == "__main__":
    mp.freeze_support()   # needed on Windows for ProcessPoolExecutor
    print("=" * 62)
    print(" CONCURRENCY, PARALLELISM AND DISTRIBUTION - MEASURED EVIDENCE")
    print(" Cristian Carrera - ITLA - AI and IoT 2026-C-2")
    print("=" * 62)
    demostrar_espera()
    demostrar_calculo()
    demostrar_carrera()
    print("\nEnd of the demonstration.\n")
