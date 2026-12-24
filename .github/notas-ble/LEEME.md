# frost-ble-convivencia (24/12/2026)

BLE de la web y del MIDI más liviano, para sumarlo al lado del audio por Bluetooth clásico. Hecho en la nube sobre el
main público de freelender/frost-gp5 (`974a78f`, 0.4.0). Nada subido a GitHub, nada probado en el pedal.

- `PLAN.md`: cómo está hecho el BLE, qué se midió, dónde choca con el clásico, los dos caminos de integración, orden
  y qué medir en el pedal. **Empezar por acá.**
- `patches/`: 4 commits sobre main (rama local `ble/convivencia-clasico`).
  - 0001 interrupción BLE que solo mueve paquetes (L2CAP/ATT/BLE-MIDI al bucle principal), el bucle principal
    apaga solo las líneas del Bluetooth, `gp5_bt_coexist()` para cuando suena el A2DP.
  - 0002 diagnóstico `bt_diag.py load` / `load-reset` (7E 5A 7F / 7E 5A 7E).
  - 0003 `ble_midi_port.h`: el BLE-MIDI sin hardware, para usarlo con otro stack Bluetooth.
  - 0004 guía de compilación.
- `ble-convivencia.bundle`: los mismos commits (`git fetch ble-convivencia.bundle ble/convivencia-clasico:ble-convivencia`).
- `medicion/`: cómo se midió. `resultados.txt` (pila y simulador, antes y después), `harness.c` + `run.sh`
  (simulador Andes), `measure.sh` + `chain.py` (pila con `-fstack-usage`), `stage_ble.py` (arma el driver como lo
  arman los builders de 48 kHz). Sirven para repetirlo sobre la rama de la PC.

Pruebas: las de Bluetooth (35: `test_ble_coexistence`, `test_media_bluetooth`, `test_ble_midi_port`,
`test_media_platform`) pasan con los checkouts fijados de OpenGP5. La suite completa también: 1588 pruebas, 15 salteadas, 0 fallas. `tools/check_repository.py` pasa.
