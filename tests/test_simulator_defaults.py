import json
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


def test_simulator_starts_at_normal_line_voltage_and_below_inverter_limit():
    diagram = json.loads((ROOT / "SmartPowerRD" / "diagram.json").read_text(encoding="utf-8"))
    parts = {part["id"]: part for part in diagram["parts"]}

    # Wokwi potentiometer values range from 0 to 1000; the sketch scales ADC
    # readings from 0 to 4095 into its configured 0-to-260 V measurement.
    voltage_l1 = int(parts["potV1"]["attrs"]["value"]) / 1000 * 260
    voltage_l2 = int(parts["potV2"]["attrs"]["value"]) / 1000 * 260
    current_l1 = int(parts["potI1"]["attrs"]["value"]) / 1000 * 30
    current_l2 = int(parts["potI2"]["attrs"]["value"]) / 1000 * 30
    total_power = (voltage_l1 * current_l1 + voltage_l2 * current_l2) * 0.92

    assert 100 <= voltage_l1 <= 135
    assert 100 <= voltage_l2 <= 135
    assert total_power < 2400
