# Guardado: web con los cambios de Flat Lite / Flat Noir (25/12/2026)

Esta rama guarda la web más nueva del fork con nuestro trabajo en las skins poster
(Flat Lite / Flat Noir) para recuperarla después. La web que se publica ahora es la del
`main` de Alex (rama `web/publicar-alex-20261226`), que no tiene estos cambios.

Nada se borró: todas las ramas de abajo siguen en el fork tal como estaban.

## Qué tiene esta rama

Punto de partida: `web/celu-041-20261225` (1201a7a, web 1.21.0), encima del `main` de
Alex 5dcc333 (25/12). Comparado con el `main` de Alex de hoy (655d21e, web 1.20.0):

- Skins Flat Lite / Flat Noir: `color.js`, `color-poster.css`, `color-shell.css`,
  `color-kit.css`, `color-ui.css`, `color-dark.css`, `poster.js`, palancas nuevas
  (`gear/color/toggle-*.webp`).
- Diseño para celular en todas las skins: `mobile.css` (900 líneas), `phone_menu.js`,
  `phone_sections.js`, `drop_menu.js`, `frost_bar.js`.
- Cambios a la skin Frost: pantallas enteras en compu ("One screen per page") y el sistema
  de tipografía ("Frost type system") en `studio.css`, barra única, `rig.css`.
- Bluetooth: listas del pedal que cargan más rápido y aguantan enlaces lentos (`ble.js`,
  `store.js`, `live.js`), guía de Bluetooth (`bluetooth_help.js`).
- Español y portugués de todo lo anterior.

## Otras ramas con trabajo de web que no está en el main de Alex

| Rama | Commit | Web | Qué tiene |
|---|---|---|---|
| `web/celu-041-20261225` | 1201a7a | 1.21.0 | Lo mismo que esta rama (sin este archivo). |
| `web/ble-listas-20261225` | 15ffd33 | 1.19.2 | Historia completa, commit por commit, del celular, Flat y listas BT (sobre Alex 974a78f). |
| `web/bt-48k-20261224` | bb8afb6 | 1.19.1 | Paso intermedio de la anterior. |
| `web/usb-backing-20261224` | 12d1876 | 1.18.44 | Backing tracks por cable y una sola salida de audio. Línea vieja 1.18.4x. |
| `web/instrument-button-20261224` | c1f0a33 | 1.18.43 | Botón Guitar/Bass de ancho fijo con íconos. Línea vieja. |
| `web/drums-backup-20261223` | 6c04bbf | 1.18.42 | Drums en una lista con 4/4 y 3/4, Backup explicado. Línea vieja. |
| `web/frost-type-20261223` | 0eae4b1 | 1.18.37 | Tipografía y superficies planas de la skin Frost. |
| `web/frost-fit-mobile-20261222` | a9049c9 | 1.18.20 | Frost en una pantalla en compu, unido al celular. |

Las tres de la línea 1.18.4x (drums, botón, backing USB) se hicieron sobre una base vieja
y no están en `web/celu-041-20261225`; para recuperarlas hay que portarlas a mano.

## Cómo recuperarlo

    git fetch origin web/poster-skins-guardado-20261225
    git checkout -b web/recuperar-flat origin/web/poster-skins-guardado-20261225
    git merge alex/main     # traer lo nuevo de Alex; esperar conflictos en web/

Lo que pueda haber quedado sin subir en la PC no está acá.
