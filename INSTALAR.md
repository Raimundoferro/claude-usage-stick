# Chispa: pantalla de uso de Claude Code en una T-Display S3

## Para ti

1. Conecta la placa al PC con un cable USB que sea de datos.
2. Abre Claude Code en una carpeta donde quieras dejar el proyecto y escribe:

   > Clona la rama `chispa` de https://github.com/Raimundoferro/claude-usage-stick, lee INSTALAR.md e instala Chispa en mi pantalla.

**Solo vale para la LilyGo T-Display S3 de 1,9" con pantalla LCD** (170×320). No la cargues en la AMOLED ni en otra placa.

## Para Claude

Ayuda a la persona a instalar lo siguiente. Habla en su idioma y pide confirmación antes de flashear, de modificar `settings.json` o de configurar el arranque automático.

### Contenido

Estás en la rama `chispa`: claude-usage-stick 3.1.0 con la interfaz Chispa.

| Ruta | Qué es |
|---|---|
| `src/buddy.cpp` | La pantalla de Chispa |
| `companion/chispa.py` | Programa del PC que envía por USB el modelo, la caché, el contexto y las sesiones |
| `companion/statusline.js` | Barra de estado de Claude Code; guarda los datos que lee `chispa.py` |

### 1. Comprobaciones

- Confirma con la persona que la placa es la T-Display S3 LCD de 1,9".
- Hacen falta Python 3 y Node.js. `pip install platformio esptool pyserial`
- Busca el puerto serie (VID USB `303A`) y ejecuta `python -m esptool --port PUERTO flash-id`. Debe ser un ESP32-S3 con 16 MB de flash y 8 MB de PSRAM. Si no, detente.

### 2. Copia de seguridad

```
python -m esptool --port PUERTO --baud 921600 read-flash 0 0x1000000 copia-original.bin
```

Tarda unos 5 minutos. La copia puede contener la WiFi y el token cifrado de la persona: guárdala en su PC, fuera del repositorio, y no la compartas ni la subas a ningún sitio.

### 3. Cargar el firmware

Si `chispa.py` está en marcha, deténlo antes. Desde la raíz del repositorio:

```
python -m platformio run -e tdisplay-s3 -t upload --upload-port PUERTO
```

La primera compilación descarga las herramientas y tarda varios minutos. No borres la flash: así se conserva la configuración si la placa ya usaba este proyecto. Si la carga se corta, repítela.

### 4. Configurar la placa (la persona, no Claude)

No pidas ni escribas en el chat el token, la contraseña de la WiFi ni el PIN.

- **Si ya estaba configurada:** solo tiene que meter su PIN.
- **Si es nueva:** la pantalla muestra una red `ClaudeMonitor-XXXX` y su contraseña. Se conecta a ella con el móvil, abre `http://192.168.4.1` y rellena la WiFi (de 2,4 GHz), el token que da `claude setup-token` y un PIN de 4 cifras.
- **PIN en la placa:** el botón BOOT cambia la cifra y el botón IO14 la confirma.

### 5. Barra de estado

`chispa.py` lee `~/.claude/statusline-input.json`, que escribe la barra de estado.

- Si la persona **no** tiene `statusLine` en `~/.claude/settings.json`: copia `companion/statusline.js` a `~/.claude/` y añade, con la ruta real:
  ```json
  "statusLine": { "type": "command", "command": "node \"C:/Users/USUARIO/.claude/statusline.js\"" }
  ```
- Si **ya** tiene una: no la sustituyas. Haz que guarde en `~/.claude/statusline-input.json` el JSON que recibe por la entrada estándar, sin cambiar lo que muestra.

### 6. Programa del PC

- Prueba: `python companion/chispa.py --print` debe mostrar un JSON con `model` (tras usar Claude Code al menos una vez con la barra de estado activa).
- Arranque: `python companion/chispa.py` (solo una instancia).
- Arranque automático en Windows, si la persona quiere: un acceso directo en la carpeta `shell:startup` que ejecute `pythonw.exe "RUTA\companion\chispa.py"`. En macOS o Linux, usa el equivalente del sistema.

### 7. Verificación

Pide a la persona que mire la pantalla tras meter el PIN. Debe aparecer Chispa, el modelo en uso arriba y el proyecto abajo. Si abajo pone «sin enlace con el PC», `chispa.py` no está enviando datos.

## Qué significa lo que se ve

| Chispa | Significado |
|---|---|
| Naranja → violeta → azul | La caché se va enfriando |
| Azul hielo y tiritando | Caché fría |
| Salta con estrellas | Claude está trabajando |
| Salta con «!» | Una sesión espera tu respuesta |
| Suda | Más del 85 % de uso |
| Duerme | No hay sesiones abiertas |
| Confeti | Se ha reiniciado un límite |

## Volver a la versión original

Con el flasher web del proyecto original: https://oauramos.github.io/claude-usage-stick/
