"""
================================================================================
EXAMPLE 5 (part 2) - THE GATEWAY OF THE DISTRIBUTED SYSTEM
================================================================================
Course    : Artificial Intelligence and Internet of Things (2026-C-2)
Professor : Luis Bessewell Feliz
Student   : Cristian Carrera - ITLA

This program runs on the PC (or on a Raspberry Pi) and closes the loop of the
distributed system: it subscribes to ALL the SmartPower nodes, adds up the
household consumption, detects nodes that went down and, if the battery bank
cannot keep up, sends the load-shedding command.

It is the counterpart of the board: here you can see that "distributed" does
not mean "several Arduinos", but several autonomous processes, on different
machines, coordinated only through messages.

One THREAD per responsibility is used:
  - The network thread (the one paho-mqtt creates) receives the messages.
  - The supervisor thread checks every 5 s who stopped reporting.
  - The main thread prints the dashboard.
All three touch the state dictionary, so it is protected with a Lock: it is
exactly the same problem as Example 4, but in Python.

INSTALLATION
------------
    pip install paho-mqtt

RUNNING
-------
    python gateway_concentrador.py
================================================================================
"""

import json
import threading
import time
from collections import defaultdict

import paho.mqtt.client as mqtt

BROKER = "test.mosquitto.org"
PUERTO = 1883

BASE = "itla/smartpower-rd"
TOPICO_DATOS = f"{BASE}/nodos/+"
TOPICO_ESTADO = f"{BASE}/estado/+"
TOPICO_ORDENES = f"{BASE}/ordenes"

# If total consumption goes above this, the inverter cannot cope and loads must be shed.
LIMITE_INVERSOR_W = 2400.0
SEGUNDOS_SIN_REPORTAR = 10.0

# --- State shared among the three threads ------------------------------------
nodos = defaultdict(lambda: {"w": 0.0, "visto": 0.0, "estado": "?", "seq": 0})
candado = threading.Lock()          # <-- Python's mutex
deslastre_activo = False


def al_conectar(cliente, datos, banderas, rc, propiedades=None):
    print(f"[MQTT] Connected to the broker (code {rc})")
    cliente.subscribe(TOPICO_DATOS)
    cliente.subscribe(TOPICO_ESTADO)


def al_recibir(cliente, datos, mensaje):
    """Runs on the NETWORK THREAD that paho-mqtt creates."""
    topico = mensaje.topic
    texto = mensaje.payload.decode("utf-8", errors="replace")

    if "/estado/" in topico:
        nombre = topico.rsplit("/", 1)[-1]
        with candado:                              # critical section
            nodos[nombre]["estado"] = texto
            nodos[nombre]["visto"] = time.time()
            if texto == "offline":
                nodos[nombre]["w"] = 0.0
        print(f"[STATE] {nombre} -> {texto}")
        return

    try:
        d = json.loads(texto)
    except json.JSONDecodeError:
        print(f"[WARNING] Unreadable message on {topico}: {texto!r}")
        return

    nombre = d.get("nodo", "unknown")
    with candado:                                  # critical section
        # Messages can arrive out of order: old ones are dropped using the
        # sequence number each node keeps on its own.
        if d.get("seq", 0) < nodos[nombre]["seq"]:
            print(f"[WARNING] Out-of-order message from {nombre}, dropped")
            return
        nodos[nombre]["seq"] = d.get("seq", 0)
        nodos[nombre]["w"] = float(d.get("w", 0.0))
        nodos[nombre]["visto"] = time.time()
        nodos[nombre]["estado"] = "online"


def supervisor(cliente, parar):
    """Thread 2: detects silent nodes and decides on load shedding."""
    global deslastre_activo

    while not parar.is_set():
        time.sleep(5)
        ahora = time.time()

        with candado:
            for nombre, d in nodos.items():
                if d["estado"] == "online" and ahora - d["visto"] > SEGUNDOS_SIN_REPORTAR:
                    d["estado"] = "NO RESPONSE"
                    d["w"] = 0.0
                    print(f"[ALERT] {nombre} stopped reporting")

            total = sum(d["w"] for d in nodos.values() if d["estado"] == "online")

        if total > LIMITE_INVERSOR_W and not deslastre_activo:
            deslastre_activo = True
            cliente.publish(TOPICO_ORDENES, "apagar")
            print(f"[COMMAND] {total:.0f} W > {LIMITE_INVERSOR_W:.0f} W -> LOAD SHEDDING")
        elif total < LIMITE_INVERSOR_W * 0.8 and deslastre_activo:
            deslastre_activo = False
            cliente.publish(TOPICO_ORDENES, "encender")
            print(f"[COMMAND] {total:.0f} W -> loads restored")


def tablero(parar):
    """Main thread: only presents the information."""
    while not parar.is_set():
        time.sleep(3)
        with candado:
            instantanea = {n: dict(d) for n, d in nodos.items()}

        if not instantanea:
            print("(waiting for nodes...)")
            continue

        total = sum(d["w"] for d in instantanea.values() if d["estado"] == "online")
        print("\n" + "=" * 58)
        print(f"{'NODE':<22}{'STATE':<16}{'POWER':>12}{'SEQ':>8}")
        print("-" * 58)
        for nombre, d in sorted(instantanea.items()):
            print(f"{nombre:<22}{d['estado']:<16}{d['w']:>10.1f} W{d['seq']:>8}")
        print("-" * 58)
        print(f"{'HOUSEHOLD TOTAL':<38}{total:>10.1f} W")
        print(f"Inverter capacity: {LIMITE_INVERSOR_W:.0f} W   "
              f"Load shedding: {'ON' if deslastre_activo else 'no'}")
        print("=" * 58)


def main():
    parar = threading.Event()

    cliente = mqtt.Client(client_id="concentrador-smartpower-rd")
    cliente.on_connect = al_conectar
    cliente.on_message = al_recibir
    cliente.connect(BROKER, PUERTO, keepalive=60)

    cliente.loop_start()                       # thread 1: network (paho creates it)
    h = threading.Thread(target=supervisor,    # thread 2: supervision
                         args=(cliente, parar), daemon=True)
    h.start()

    try:
        tablero(parar)                         # thread 3: presentation
    except KeyboardInterrupt:
        print("\nClosing the gateway...")
    finally:
        parar.set()
        cliente.loop_stop()
        cliente.disconnect()


if __name__ == "__main__":
    main()
