# Plan: BLE de la web y MIDI al lado del audio por Bluetooth clásico (24/12/2026)

Para la sesión de la PC, rama local `bt-48k-local-20261223` (main 0.4.0 + A2DP). Todo lo de acá se hizo en la
nube sobre el main público (`974a78f`). No vi tu rama, así que donde algo depende de cómo está armado tu A2DP lo
digo y doy los dos caminos.

## 1. Cómo está hecho hoy el BLE (main 0.4.0)

- No hay tareas ni RTOS. El BLE es el driver propio de OpenGP5 1.2.0 (`platform/nds32/bt/ble.c` del pin
  OpenGP5Media `dd399a2`), que Frost adapta al compilar (`tools/media_compat.py`,
  `tools/build_native_nam.py: adapt_bluetooth / shorten_request_wait`, `firmware/controller/media_bluetooth.inc`).
- Corre entero en dos interrupciones: línea 18 (temporizador fino del núcleo clásico, que el BLE usa de alarma) y
  línea 19 (fin de evento BLE). Las dos a nivel 2, por encima del enlace de audio (nivel 3), o sea que se anidan
  encima del audio. En la interrupción se hacía todo: copiar paquetes, LL, L2CAP, ATT, BLE-MIDI y armar respuestas.
- Un solo servicio útil: BLE-MIDI (una característica). La web y el MIDI usan el mismo canal: la web manda SysEx por
  BLE-MIDI. MTU 23 (20 bytes por notificación). Una conexión, como periférico.
- Intervalo: el pedal pide 7,5..15 ms 1,5 s después de conectar (iPhone: 15 ms). Anuncio cada ~100 ms.
- Memoria: EM de 4 KB en 0x20048000. Colas: SysEx 256 eventos (1 KB), envío 32 paquetes (928 B).

## 2. Qué mide cada cosa (nube: compilador Andes 4.9.4 del pin y su simulador)

| | antes | después |
|---|---|---|
| Pila, cadena más profunda de la interrupción BLE | 288 B | 176 B |
| Pila extra cuando el BLE se anida sobre el audio (cadena + 172 B de entrada) | ~460 B | ~348 B |
| Instrucciones de la interrupción: evento vacío / paquete vacío | 435 / 490 | 430 / 490 |
| Interrupción: 1 escritura BLE-MIDI de la web (20 B) | 1541 | 954 (-38 %) |
| Interrupción: 4 escrituras en un evento | 4910 | 2575 (-48 %) |
| Interrupción: descubrimiento de servicios GATT | 1447 | 695 (-52 %) |
| Bucle principal: respuesta de 64 eventos, todo apagado como máximo | 10.663 instr. | 22 instr. |
| RAM del driver (bss) | 2270 B | 2277 B (cola SysEx 1 KB -> 512 B, cola nueva 448 B) |
| Código | 10,3 KB | 10,8 KB |

El simulador cuenta una instrucción por ciclo y no modela las esperas de la EM sin caché, así que en el pedal son
algo más. Detalle y scripts para repetirlo sobre tu rama: `medicion/`.

**Conclusión sobre el procesador:** el BLE conectado sin tráfico, a 7,5 ms, son unas 65.000 instrucciones por
segundo, 0,02 % de 320 MHz (aunque la EM las hiciera 10 veces más lentas, menos de 0,3 %). Con la web mandando, son
ráfagas cortas. El 91 a 94 % que mediste no viene del BLE. Lo que sí pesa es:

1. **La pila:** el BLE se anida encima del audio. Con 1,2 KB libres, sumar el BLE a nivel 2 deja ~0,85 KB (antes
   de estos parches, ~0,75 KB). Esto supone que tu medida de 1,2 KB es sin el BLE corriendo.
2. **La radio:** el driver de OpenGP5 supone que es dueño del núcleo RivieraWaves (ver 3). Con otro stack clásico
   en el mismo núcleo, los dos no pueden convivir tal como están.
3. **El tiempo de aire:** eventos BLE cada 7,5 ms le roban ranuras al A2DP. Por eso el modo de convivencia pide
   30..45 ms.

## 3. Dónde choca con el clásico (el driver de OpenGP5 tal como está)

- `fine_timer()`: escribe `BT+0x0C = 0x200` (pisa toda la máscara de interrupciones del núcleo clásico) y
  `BT+0x18 = 0x200`.
- `gp5_bt_irq` (línea 18): lee y borra **todos** los bits de estado del núcleo clásico, no solo el del temporizador.
- `ble_start` y `gp5_bt_set_enabled`: `BT+0x18 = 0xFFFFFFFF` y `BT+0x0C = 0` (apagan las interrupciones clásicas).
- `rf_setup`: escribe la temporización de radio clásica (`BT+0x28`, `0x70..0x80`, `0x1E0`) y el módem.
- `system_on`: base y tamaño de la EM (`0x40030070..0x7C`), `em_clear` borra los primeros 4 KB de la EM.
- La tabla de intercambio (16 entradas, `slot & 15`) es compartida: el BLE arma entradas sin coordinar con el
  planificador clásico, y usa el temporizador fino del clásico como alarma.

## 4. Los dos caminos

### Camino A (lo más probable si tu A2DP usa la librería del fabricante para la radio)

La librería del fabricante ya arbitra clásico y BLE en el mismo núcleo, así que el BLE debería ir por ella y no
por el driver de OpenGP5. Lo que se reutiliza de Frost es la capa de arriba:

1. No compilar `bt/ble.c` ni `bt/gp5_bt.c`, no llamar a `gp5_bt_start()`; las líneas 18/19 quedan para la librería.
2. Ver qué variante enlazás: el SDK público trae `libBtStack_Std.a` (con BLE) y `libBtStack_Std_NoBle.a` (sin BLE).
   Si es la NoBle, el BLE no existe en esa imagen: eso solo explicaría "la web y el MIDI no andan".
3. Armar en la librería un periférico con el servicio BLE-MIDI (`03B80E5A-EDE8-4B33-A751-6CE34EC4C700`,
   característica `7772E5DB-3868-4112-A1A9-F2669D106BF3`: leer, escribir sin respuesta, notificar, con CCCD).
   Nombre "Frost" en el anuncio y en Device Name (0x2A00). En el `ble_api.h` público las piezas se llaman
   `InitBleStack`, `GATT_SERVER_PROFILE` (`attr_write`), `GattServerNotify`, `GattServerCanSendNotifyOrIndication`,
   `SetAdvertisingData`, `SetScanResponseData`, `SetAdvIntervalParams` y los eventos `BLE_STACK_CONNECTED` /
   `BLE_STACK_DISCONNECTED`. Son nombres de la cabecera pública; no lo probé con la librería.
4. Enchufar `firmware/controller/ble_midi_port.h` (parche 0003): `attr_write` a la característica ->
   `frost_blemidi_on_write`; CCCD -> `frost_blemidi_set_notify`; conectar o desconectar -> `frost_blemidi_reset`;
   `gp5_midi_port_read` / `gp5_midi_port_write` llaman a `frost_blemidi_port_read` / `_port_write`, cuyo callback
   hace `GattServerNotify`. Todo en el bucle principal. Así el parser de protocolo de Frost no cambia y la web
   funciona igual (está probado contra el codificador y decodificador de `web/ble.js`).
5. Anuncio lento mientras suena música (la API tiene `SetAdvIntervalParams`; 417,5 ms = 668 unidades de 0,625 ms).
   El pedido de intervalo de conexión no está en la cabecera pública; si no hay forma, queda el que elige el celu
   (Android ~45 ms), que para convivir está bien.
6. Si los callbacks de la librería corren en interrupción, copiar la escritura a una cola y procesarla en el
   bucle principal, igual que hace el parche 0001.

### Camino B (si el clásico es código propio de Frost y el BLE sigue siendo el de OpenGP5)

1. Aplicar los parches 0001 y 0002 (abajo, orden y archivos).
2. Hacer cooperativos los accesos de la sección 3: `fine_timer` con `BT+0x0C |= 0x200` y borrar solo `0x200`;
   `gp5_bt_irq` que borre solo `0x200` y le pase el resto al manejador clásico; `ble_start` y `set_enabled` sin tocar
   bits clásicos; `rf_setup` antes del arranque clásico; layout de EM que no se pise.
3. Lo difícil: repartir la tabla de intercambio entre los dos planificadores (qué ranuras arma cada uno). Eso no se
   puede hacer sin ver tu código clásico.

## 5. Qué traen los parches (sobre main `974a78f`, rama `ble/convivencia-clasico`)

- **0001** `tools/build_native_nam.py` (`lighten_bluetooth`, se aplica en los dos builders de 48 kHz),
  `tools/build_native_frost.py`, `firmware/controller/media_bluetooth.inc`, pruebas.
  - L2CAP, ATT, BLE-MIDI y la cola SysEx pasan al bucle principal (cola de 16 paquetes). LL queda en la
    interrupción porque tiene instantes. Buffers de la interrupción estáticos.
  - El bucle principal protege sus colas apagando solo las líneas 18 y 19 (`FROST_BT_LINES`), no todo.
    Si la línea 18 es del stack clásico: `-DFROST_BT_LINES='(1u<<19)'`.
  - `gp5_bt_coexist(1)` (llamala al empezar a sonar el A2DP, `gp5_bt_coexist(0)` al parar): pide 30..45 ms a la
    conexión viva, anuncia cada 417,5 ms y, si compilás con `-DFROST_BLE_COEX_LEVEL=3u`, baja la interrupción BLE
    al nivel del audio (no se anida: pila extra 0 B). El 3 no está probado en el pedal; por defecto queda en 2.
  - Cola SysEx 256 -> 128 eventos.
- **0002** `firmware/controller/media_io.c`, `tools/bt_diag.py`: `python tools/bt_diag.py load` (7E 5A 7F) y
  `load-reset` (7E 5A 7E, reinicia los picos): interrupción más larga en µs, pico y descartes de la cola, modo,
  intervalo y contadores.
- **0003** `firmware/controller/ble_midi_port.h` (+ pruebas): el BLE-MIDI <-> puerto SysEx sin hardware, para el
  camino A.
- **0004** la guía de compilación.

Para traerlo a tu rama: `git fetch <ruta>/ble-convivencia.bundle ble/convivencia-clasico:ble-convivencia` y
`git cherry-pick 974a78f..ble-convivencia` (o `git am patches/*.patch`). Toca archivos que tu rama A2DP
probablemente también toca (`build_native_frost.py`, `media_bluetooth.inc`, `media_io.c`): revisá conflictos ahí.

## 6. Orden sugerido en tu rama

1. Ver cuál es tu caso (sección 4): ¿la radio clásica la maneja la librería? ¿qué variante?
2. Camino A: pasos 1 a 6 de 4A con el parche 0003. Camino B: parches 0001 y 0002, después los accesos cooperativos.
3. Llamar `gp5_bt_coexist(1/0)` desde donde arranca y para el stream A2DP (camino B; en el A, el equivalente con la
   API de la librería).
4. Probar en el pedal con BLE a nivel 2. Si la pila queda corta, probar `FROST_BLE_COEX_LEVEL=3u` o agrandar la pila
   del controlador en `start/app.ld` si sobra RAM (hoy 4 KB; la comprobación de `stack_check.py` usa 4096).

## 7. Qué medir en el pedal y qué esperar

| Medida | Cómo | Esperado |
|---|---|---|
| Pila libre con BLE conectado, web abierta y música | tu método de los 1,2 KB | ~0,85 KB a nivel 2; ~1,2 KB a nivel 3 (sin probar) |
| Procesador del audio con BLE conectado sin tráfico | el mismo % de tu prueba de 20 min | +0 a +1 punto |
| Procesador en ráfagas de la web (cambiar efectos) | idem, pico | picos cortos, +1 a +2 puntos |
| Interrupción BLE más larga | `bt_diag.py load-reset`, usar la web 1 min, `bt_diag.py load` | < 30 µs; en la nube 3 a 8 µs sin las esperas de la EM |
| Cola del bucle principal | `bt_diag.py load` | pico <= 16, descartes 0 |
| Intervalo con música | `bt_diag.py load` | 30..45 ms tras el pedido (iPhone y Android lo aceptan) |
| Cortes del A2DP | 20 min de NAM + música + web abierta y usándola | 0 cortes |
| Eventos BLE perdidos | `bt_diag.py` (missed, late) antes y durante la música | que la web no pierda respuestas |

## 8. Lo que no se pudo medir en la nube

- Nada se probó en el pedal ni con tu rama. Los números son del simulador (1 instrucción por ciclo) y del
  compilador (`-fstack-usage`). Las esperas reales de la EM, la latencia del bucle principal y el tiempo de aire
  compartido con el A2DP solo se ven en el pedal.
- El bucle principal ahora hace el trabajo de L2CAP/ATT: si en tu rama una vuelta del bucle tarda mucho (pantalla,
  flash), las respuestas a la web tardan eso más y la cola de 16 paquetes podría llenarse. `bt_diag.py load` lo
  muestra (descartes).
- La cadena de pila del bucle principal por el BLE subió de 184 a 344 B; solo importa si ese es el camino más hondo
  del bucle principal, lo que no pude comprobar sin la imagen completa.
- `FROST_BLE_COEX_LEVEL=3u`: con drivers viejos y eventos de 7,5 ms perdía la mayoría de eventos detrás del NAM.
  Con 30..45 ms debería alcanzar, pero hay que verlo.
- No vi tu rama ni la librería del fabricante en acción; el camino A sale de la cabecera pública del SDK.
