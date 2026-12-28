# Detector de gas con ESP8266 y MQ-2

Mide gas y humo con un sensor MQ-2. Muestra el estado en una página web local y, al detectar gas, hace parpadear el LED de la placa.

> **Proyecto casero: no reemplaza a un detector de gas certificado.** Tampoco sirve para protegerse del monóxido de carbono.

**Pendiente:** calibrar después de 24 a 48 horas de uso y probar la alarma con gas.

## Materiales

- LoLin NodeMCU V3 (ESP8266, 4 MB de flash)
- Módulo MQ-2 de 4 pines (probado con el de SunFounder)
- 1 resistencia de 180k, o 2 de 10k

## Conexión

Desenchufá el USB antes de cablear.

| MQ-2 | LoLin V3 |
|---|---|
| VCC | VU (5V), no 3V |
| GND | G |
| AO | A0, a través de la resistencia o el divisor |
| DO | sin conectar |

```
Opción 1:  AO ──[180k]── A0

Opción 2:  AO ──[10k]──┬── A0
                       │
                     [10k]
                       │
                       G
```

El módulo trabaja con 5V y A0 admite hasta 3,3V, así que con mucho gas la conexión directa puede superar el límite.

Indicá la conexión usada en `FACTOR_DIVISOR`, en `src/main.cpp`:

| Conexión | Valor |
|---|---|
| AO directo a A0 (no recomendado) | `1.0` (valor actual) |
| Una resistencia de 180k | `1.5625` |
| Dos resistencias de 10k | `2.0` |

Al cambiar este valor, la calibración guardada se descarta.

## Grabar

Requiere [PlatformIO](https://platformio.org/). El puerto configurado es `COM7`; si cambia, editalo en `platformio.ini`.

```bash
pio run -t upload      # compilar y grabar
pio device monitor     # ver las lecturas
```

## Configurar el WiFi

1. Con el celular, conectate a la red `gas-sensor-XXXX`, clave `detectorgas`. `XXXX` son los últimos 4 dígitos de la MAC de la placa.
2. Si no se abre sola la página, entrá a `http://192.168.4.1`.
3. Elegí tu red (el ESP8266 solo usa 2,4 GHz) y poné la clave.
4. Abrí `http://detector-gas.local` o la IP que aparece en el monitor serie.

Si la red guardada no está disponible, la placa alterna entre reintentar y abrir la red `gas-sensor-XXXX`. El detector sigue midiendo sin WiFi, aunque puede pausarse unos segundos mientras intenta conectarse.

La página no pide clave: cualquiera conectado a tu red puede verla y usar sus botones.

## Calibrar

1. Si el sensor es nuevo o estuvo guardado, dejalo encendido de 24 a 48 horas.
2. Con aire limpio y la lectura estable, tocá **Calibrar con aire limpio** en la página.
3. Esperá 30 segundos. Si la lectura varía más de 10 %, se cancela y se conserva la calibración anterior.

El valor queda guardado aunque se corte la luz. **Sin calibrar, la alarma no funciona.**

## Estados

| Estado | Significado | Alarma activa |
|---|---|---|
| `SIN_SENSOR` | Lectura demasiado baja: revisar el cableado | No |
| `PRECALENTANDO` | Entre 5 y 15 minutos en cada arranque, hasta que la lectura se estabiliza | No |
| `SIN_CALIBRAR` | Falta calibrar | No |
| `CALIBRANDO` | 30 segundos midiendo el aire limpio | No |
| `NORMAL` | Midiendo, sin gas detectado | Sí |
| `ALARMA` | Gas detectado: el LED parpadea rápido | Sí |

## Cómo decide la alarma

Con gas, baja la resistencia del sensor. La alarma se activa si durante 3 lecturas seguidas (unos 3 segundos) cae al 50 % o menos del valor en aire limpio, y se apaga al volver al 65 %. Son valores iniciales, a ajustar con pruebas reales (`RELACION_ALARMA` y `RELACION_NORMAL`).

La página no muestra ppm porque para eso haría falta calibrar con un gas patrón. La temperatura y la humedad también afectan la lectura.

## Restaurar el firmware original

`backup/flash-original.bin` es una copia completa de lo que tenía la placa. No la compartas ni la subas a un repositorio: puede contener claves de WiFi.

```bash
esptool --port COM7 write_flash 0 backup/flash-original.bin
```
