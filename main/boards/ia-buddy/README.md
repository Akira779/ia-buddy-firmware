# IA Buddy (Valis)

Placa propia del proyecto IA Buddy: un asistente de voz de escritorio en español, dentro de
una caja impresa en 3D estilo radio antigua. Está hecha a partir de
`nologo/xingzhi-cube-1.54tft-wifi`, con los mismos pines, pero sin batería.

## Hardware

| Pieza | Pines |
| --- | --- |
| ESP32-S3 N16R8 (DevKit) | — |
| Pantalla ST7789 1,54" 240×240 (SPI) | SCL 9, SDA 10, DC 8, CS 14, RST 18, BL 13 |
| Micrófono INMP441 (I2S) | WS 4, SCK 5, SD 6 |
| Amplificador MAX98357A (I2S) | DIN 7, BCLK 15, LRC 16 (SD a 3V3) |
| Perilla KY-040 | SW en paralelo con BOOT (GPIO 0), CLK 1, DT 2 |

## Qué agrega

- **Pantallas con la perilla:** carita → reloj → clima → alarmas. Vuelve sola a la carita a los
  45 s sin tocar nada, o apenas empieza una charla.
- **Reloj** de 24 h con la fecha, en hora de Argentina (UTC-3 fija).
- **Clima** de Open-Meteo (por defecto Buenos Aires), con Valis vestido según el tiempo.
- **Alarmas y temporizadores** por voz o desde la página web. Al sonar, Valis avisa y suenan
  campanitas hasta que se aprieta la perilla. No se guardan si se corta la luz.
- **Modo noche** por voz ("modo noche", "a dormir"): baja el brillo, Valis se duerme y deja de
  escuchar. Se despierta apretando la perilla.
- **Micrófono silenciado** con pulsación larga de la perilla.
- **Página web** de configuración (ciudad del clima, brillo, alarmas). Doble clic en la perilla
  muestra la dirección.
- **Pantalla de la carita:** no muestra lo que dice el usuario, subtítulo de dos líneas, estado
  con el color del ícono del WiFi (blanco en espera, amarillo conectando, verde escuchando,
  celeste hablando), Valis con la mano en la oreja al escuchar y moviendo la boca al hablar.

## Perilla

| Gesto | Qué hace |
| --- | --- |
| Girar | Cambia de pantalla |
| Un clic | Despierta a Valis o corta la charla; apaga la alarma; sale del modo noche |
| Doble clic | Muestra la dirección de la página web |
| Mantener apretada | Silencia o activa el micrófono |

## Compilar

```sh
python scripts/build.py ia-buddy --name ia-buddy --language es-ES
```

Las caritas y la palabra de activación van aparte, en la partición de recursos (0x800000): no
cargar `generated_assets.bin` encima si ya están las caritas propias.

Las imágenes, animaciones y el sonido propios están en `buddy_assets.c`, generado por
`tools/gen_buddy.py` (usa `tools/v.py`, el dibujo de Valis).
