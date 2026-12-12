# Costos de efectos

Generado con un script a partir de `build/costs.json`. Los ciclos son por bloque de audio (64 muestras).

## 1. Resumen

- Límite de la cadena: 230.000 ciclos (83 % en la pantalla del pedal). Si la suma pasa de ahí, el pedal muestra DSP LIMIT.
- La base con la cadena vacía cuesta 19.000 ciclos (7 %).
- El bloque de audio completo son 278.494 ciclos (100 %).
- El % de cada efecto es ciclos / 278.494, igual que lo muestra la pantalla.

## 2. Qué cambió el 2026-12-12

| Efecto | Antes (%) | Ahora (%) | Antes (ciclos) | Ahora (ciclos) | RAM antes (bytes) | RAM ahora (bytes) |
|---|---|---|---|---|---|---|
| BBD | 15,8 % | 6,8 % | 43.900 | 19.000 | 1.772 | 1.392 |
| SPRING | 24,7 % | 15,1 % | 68.700 | 42.000 | 0 | 0 |
| VIBE | 15,0 % | 7,7 % | 41.900 | 21.500 | 476 | 984 |
| FACE | 15,2 % | 12,7 % | 42.200 | 35.300 | 480 | 836 |
| ACOUST | 16,4 % | 10,4 % | 45.800 | 28.900 | 1.144 | 1.376 |
| BIG PI | 13,0 % | 11,1 % | 36.100 | 30.800 | 984 | 1.060 |
| DUALECHO | nuevo | 8,3 % | - | 23.000 | - | 3.076 |

DUALECHO es un efecto nuevo, por eso no tiene valores de antes. Estos 7 costos salen del emulador y todavía no se midieron en el pedal.

## 3. Todos los efectos, de mayor a menor costo

Un asterisco (*) marca los que el comentario de `engine/load_budget.h` dice explícitamente que no se midieron en el pedal.

| Efecto | Categoría | % DSP | Ciclos | RAM (bytes) |
|---|---|---|---|---|
| OCTAVE* | PITCH | 42,9 % | 119.400 | 3.232 |
| REVERB* | REVERB | 40,1 % | 111.700 | 0 (residente) |
| SL-100 | AMP / CAPTURE | 29,1 % | 81.000 | 2.120 |
| NAM | AMP / CAPTURE | 28,0 % | 78.000 | 5.468 |
| CLEARCOAT* | REVERB | 27,4 % | 76.200 | 4.136 |
| BROWN | AMP / CAPTURE | 26,2 % | 73.100 | 4.436 |
| CALI | AMP / CAPTURE | 26,2 % | 73.100 | 4.436 |
| UK-800 | AMP / CAPTURE | 26,2 % | 73.100 | 4.436 |
| VERBITY2* | REVERB | 24,2 % | 67.300 | 2.784 |
| FREEZE* | REVERB | 22,6 % | 63.000 | 2.760 |
| DROP* | PITCH | 16,7 % | 46.600 | 2.644 |
| BLAST | DISTORTION | 15,8 % | 43.900 | 1.964 |
| SPACE | REVERB | 15,2 % | 42.300 | 0 (residente) |
| ORANGE | DISTORTION | 15,2 % | 42.200 | 0 (residente) |
| SPRING* | REVERB | 15,1 % | 42.000 | 0 (residente) |
| SHIMMER* | REVERB | 15,0 % | 41.800 | 4.288 |
| BLUESY | OVERDRIVE | 14,8 % | 41.200 | 2.400 |
| HORSE | OVERDRIVE | 14,1 % | 39.300 | 2.040 |
| US-DLX | AMP / CAPTURE | 14,1 % | 39.200 | 4.436 |
| OBSESS | OVERDRIVE | 13,9 % | 38.800 | 1.928 |
| CHIME | AMP / CAPTURE | 13,6 % | 37.800 | 4.436 |
| US-DBL | AMP / CAPTURE | 13,6 % | 37.800 | 4.436 |
| MEGA | DISTORTION | 13,5 % | 37.700 | 1.600 |
| JAZZ | AMP / CAPTURE | 13,5 % | 37.600 | 4.436 |
| MOUSE | DISTORTION | 13,4 % | 37.200 | 2.824 |
| PLUS | DISTORTION | 12,8 % | 35.600 | 2.284 |
| FACE* | DISTORTION | 12,7 % | 35.300 | 836 |
| WARBLE | MODULATION | 12,0 % | 33.500 | 312 |
| ROTARY | MODULATION | 11,8 % | 32.900 | 524 |
| REVERSE* | REVERB | 11,7 % | 32.700 | 2.052 |
| NOISEX | DYNAMICS / EQ | 11,6 % | 32.400 | 500 |
| SAW | DISTORTION | 11,6 % | 32.200 | 1.488 |
| DUCKVERB* | REVERB | 11,3 % | 31.600 | 2.416 |
| YELLOW | OVERDRIVE | 11,3 % | 31.500 | 768 |
| BIG PI* | DISTORTION | 11,1 % | 30.800 | 1.060 |
| JET | MODULATION | 10,7 % | 29.900 | 288 |
| CALIEQ | DYNAMICS / EQ | 10,7 % | 29.700 | 744 |
| FOXY | MODULATION | 10,6 % | 29.600 | 396 |
| WARM | MODULATION | 10,4 % | 29.000 | 0 (residente) |
| ACOUST* | UTILITY / CAB | 10,4 % | 28.900 | 1.376 |
| LADY | MODULATION | 10,3 % | 28.800 | 308 |
| EQ-7 | DYNAMICS / EQ | 10,3 % | 28.600 | 376 |
| MB-CMP | DYNAMICS / EQ | 10,2 % | 28.300 | 416 |
| PING | DELAY | 10,2 % | 28.300 | 1.096 |
| TAPE | DELAY | 10,1 % | 28.200 | 2.056 |
| LOFI* | REVERB | 9,9 % | 27.600 | 4.972 |
| BREAK | OVERDRIVE | 9,8 % | 27.300 | 1.416 |
| TAPESAT* | OVERDRIVE | 9,6 % | 26.800 | 1.232 |
| BASS | PITCH | 9,1 % | 25.300 | 648 |
| IR | UTILITY / CAB | 8,6 % | 23.900 | 0 (residente) |
| DELAY | DELAY | 8,3 % | 23.100 | 0 (residente) |
| DUALECHO* | DELAY | 8,3 % | 23.000 | 3.076 |
| CLIPPER* | DISTORTION | 8,1 % | 22.600 | 2.168 |
| FLANGE | MODULATION | 8,1 % | 22.500 | 0 (residente) |
| SCREAM | OVERDRIVE | 8,0 % | 22.300 | 892 |
| BLEND | DYNAMICS / EQ | 8,0 % | 22.200 | 580 |
| ENVWAH | MODULATION | 7,8 % | 21.700 | 1.524 |
| VIBE* | MODULATION | 7,7 % | 21.500 | 984 |
| DIGI | DELAY | 7,2 % | 20.100 | 2.232 |
| BBD* | DELAY | 6,8 % | 19.000 | 1.392 |
| H-TREM | MODULATION | 6,7 % | 18.700 | 252 |
| PHASE | MODULATION | 6,6 % | 18.300 | 308 |
| NOISE | DYNAMICS / EQ | 6,2 % | 17.400 | 440 |
| CHORUS | MODULATION | 6,1 % | 17.100 | 0 (residente) |
| SWELL | DYNAMICS / EQ | 5,8 % | 16.200 | 272 |
| DOUBLER* | MODULATION | 5,6 % | 15.700 | 824 |
| RANGER | OVERDRIVE | 5,5 % | 15.200 | 224 |
| OCTAVIA* | DISTORTION | 5,2 % | 14.500 | 936 |
| WAH | MODULATION | 4,7 % | 13.200 | 624 |
| RING | MODULATION | 4,7 % | 13.100 | 108 |
| OPTO* | DYNAMICS / EQ | 4,6 % | 12.800 | 748 |
| HPF | UTILITY / CAB | 4,6 % | 12.800 | 288 |
| SQUASH | DYNAMICS / EQ | 4,4 % | 12.200 | 212 |
| TREM | MODULATION | 4,4 % | 12.200 | 212 |
| LPF | UTILITY / CAB | 4,3 % | 12.100 | 312 |
| LINESEL* | UTILITY / CAB | 4,0 % | 11.200 | 0 (residente) |
| DRIVE | OVERDRIVE | 3,9 % | 10.800 | 0 (residente) |
| RAINSEL* | UTILITY / CAB | 3,8 % | 10.600 | 0 (residente) |
| SPLIT* | UTILITY / CAB | 4,4 % | 12.200 | 0 (residente) |
| CRUSH | DISTORTION | 3,5 % | 9.700 | 208 |
| GATE | UTILITY / CAB | 2,9 % | 8.200 | 0 (residente) |
| SLICER* | MODULATION | 2,0 % | 5.700 | 480 |
| BOOST | OVERDRIVE | 2,8 % | 7.900 | 148 |
| EQ | UTILITY / CAB | 2,2 % | 6.200 | 0 (residente) |
| GAIN | UTILITY / CAB | 1,3 % | 3.700 | 0 (residente) |

## 4. Costo por QUALITY / MODE

Cada efecto con un parámetro que cambia el costo. Las posiciones salen de `web/effects.json`, en orden. Con * las que el comentario dice que no se midieron en el pedal.

| Efecto | Parámetro | Posición | Ciclos | % DSP |
|---|---|---|---|---|
| SPACE | MODE | 0 = ROOM | 40.800 | 14,7 % |
| SPACE | MODE | 1 = HALL | 42.300 | 15,2 % |
| SPACE | MODE | 2 = PLATE | 53.200 | 19,1 % |
| SPACE | MODE | 3 = MOD | 68.300 | 24,5 % |
| NAM | QUALITY | 0 = ENHANCED | 78.000 | 28,0 % |
| NAM | QUALITY | 1 = STANDARD | 40.600 | 14,6 % |
| SHIMMER | QUALITY | 0 = STD* | 41.800 | 15,0 % |
| SHIMMER | QUALITY | 1 = HQ* | 41.900 | 15,0 % |
| REVERB | QUALITY | 0 = STD* | 66.700 | 24,0 % |
| REVERB | QUALITY | 1 = HQ* | 111.700 | 40,1 % |
| REVERSE | QUALITY | 0 = STD* | 17.500 | 6,3 % |
| REVERSE | QUALITY | 1 = HQ* | 32.700 | 11,7 % |
| TAPE | QUALITY | 0 = HQ | 28.200 | 10,1 % |
| TAPE | QUALITY | 1 = STD* | 19.500 | 7,0 % |
| DUALECHO | QUALITY | 0 = STD* | 22.100 | 7,9 % |
| DUALECHO | QUALITY | 1 = HQ* | 23.000 | 8,3 % |
| VERBITY2 | QUALITY | 0 = HQ* | 67.300 | 24,2 % |
| VERBITY2 | QUALITY | 1 = STD* | 30.200 | 10,8 % |
| LOFI | QUALITY | 0 = STD* | 27.600 | 9,9 % |
| LOFI | QUALITY | 1 = HQ* | 30.300 | 10,9 % |
| CLEARCOAT | QUALITY | 0 = STD* | 45.000 | 16,2 % |
| CLEARCOAT | QUALITY | 1 = HQ* | 76.200 | 27,4 % |

No se marcó SPACE ni NAM: sus costos son mediciones del pedal. En TAPE solo STD (posición 1) es estimación del emulador.

## 5. Memoria de efectos (RAM)

- El pedal tiene dos bloques: uno de 10.496 bytes y otro de 7.168 (flasheado el 2026-12-12).
- Cada efecto se redondea a múltiplos de 8 bytes.
- Los amps US-DLX, US-DBL, CHIME, JAZZ, UK-800, CALI y BROWN comparten un solo módulo (4.436 bytes).
- Un mismo efecto repetido cuenta una sola vez, y un bloque apagado ocupa igual.
- En total entran 17.664 bytes, pero cada efecto tiene que entrar entero en uno de los dos bloques.
- Los efectos con 0 bytes son residentes y no ocupan RAM de efectos.

Los que más ocupan:

| # | Efecto | Categoría | RAM (bytes) | Nota |
|---|---|---|---|---|
| 1 | NAM | AMP / CAPTURE | 5.468 |  |
| 2 | LOFI | REVERB | 4.972 |  |
| 3 | Los 7 amps (US-DLX … BROWN) | AMP / CAPTURE | 4.436 | un solo módulo para todos |
| 4 | SHIMMER | REVERB | 4.288 |  |
| 5 | CLEARCOAT | REVERB | 4.136 |  |
| 6 | OCTAVE | PITCH | 3.232 |  |
| 7 | DUALECHO | DELAY | 3.076 |  |
| 8 | MOUSE | DISTORTION | 2.824 |  |
| 9 | VERBITY2 | REVERB | 2.784 |  |

## 6. Aclaraciones

- Los costos de BBD, SPRING, VIBE, FACE, ACOUST, BIG PI, DUALECHO, OCTAVIA, SLICER, OPTO y SPLIT salen del emulador y todavía no se midieron en el pedal.
- Para los demás efectos, algunos son mediciones del pedal y otros estimaciones. Los comentarios de `engine/load_budget.h` dicen cuáles.
- Los marcados con * en la tabla del punto 3 son los que el comentario dice explícitamente que no se midieron en el pedal (emulador o conteo de instrucciones).
- Los que no tienen asterisco son mediciones del pedal, o el comentario no deja claro de dónde salen; en ese segundo caso no se marcaron.
- Las medidas del pedal se hicieron con cada efecto solo, con valores por defecto; el costo real en una cadena puede variar unos miles de ciclos.
