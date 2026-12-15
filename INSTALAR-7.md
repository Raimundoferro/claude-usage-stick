# Chispa en la pantalla CrowPanel Advance 7"

## Para ti

1. Conecta la pantalla al PC con un cable USB que sea de datos. Si Windows no la reconoce, instala el driver CH340.
2. Abre Claude Code en una carpeta donde quieras dejar el proyecto y escribe:

   > Clona la rama `chispa` de https://github.com/Raimundoferro/claude-usage-stick, lee INSTALAR-7.md e instala Chispa en mi pantalla de 7".

**Solo vale para la Elecrow CrowPanel Advance 7" (800×480).** Se ha probado en la revisión V1.5; en las V1.3 y V1.4 no.

Esta pantalla **no usa WiFi, token ni PIN**: solo muestra lo que le envía el programa del PC por USB.

## Para Claude

Ayuda a la persona a instalarlo. Habla en su idioma y pide confirmación antes de flashear, de modificar `settings.json` o de configurar el arranque automático.

### Contenido

| Ruta | Qué es |
|---|---|
| `crowpanel7/` | Firmware de la pantalla (PlatformIO, entorno `crowpanel7`) |
| `companion/chispa.py` | Programa del PC; detecta la pantalla por USB y le envía los datos |
| `companion/extras.py` | Git, lista de tareas, última petición, actividad del día y racha |
| `companion/statusline.js` | Barra de estado de Claude Code; guarda los datos que lee `chispa.py` |

### 1. Comprobaciones

- Confirma con la persona que la placa es la CrowPanel Advance 7" y mira la revisión impresa detrás.
- Hacen falta Python 3 y Node.js. `pip install platformio esptool pyserial`
- Busca el puerto serie (VID:PID USB `1A86:7522`) y ejecuta `python -m esptool --port PUERTO flash-id`. Debe ser un ESP32-S3 con 16 MB de flash. Si no, detente.

### 2. Copia de seguridad

Guarda la imagen original por si la persona quiere volver atrás. Lee la flash con velocidad baja (`--baud 230400`) y, si falla con «Corrupt data», por bloques de 1 MB (`read-flash DIRECCIÓN 0x100000 bloque.bin`). Compruébala al final con `verify-flash`. Guárdala fuera del repositorio.

### 3. Cargar el firmware

Si `chispa.py` está en marcha, deténlo antes. Desde la carpeta `crowpanel7`:

```
python -m platformio run -t upload --upload-port PUERTO
```

La primera compilación descarga las herramientas y tarda varios minutos. Si la carga se corta, repítela.

### 4. Barra de estado, programa del PC y arranque

Igual que los pasos 5 y 6 de [INSTALAR.md](INSTALAR.md). `chispa.py` detecta sola la pantalla de 7"; si también hay una T-Display conectada, alimenta las dos.

### 5. Verificación

La pantalla debe mostrar el panel con el modelo en uso y los límites. Si arriba pone «sin enlace con el PC», `chispa.py` no está enviando datos.

## Qué se ve

- **Pestañas** (abajo): Panel, Semana (historial de 7 días y ritmo) y Reloj.
- **Mascota** (izquierda): animada según lo que hace Claude: piensa, programa, ejecuta, lee, busca, usa agentes, responde, termina o se marea con un error. Su color sigue la caché y se pone amarilla con humo cuando el contexto pasa del 80 %. Celebra los logros de Claude Launcher, si lo tienes.
- **Ficha de la sesión**: rama de git y archivos sin commit, tu petición o la tarea en curso, duración, líneas y coste equivalente.
- **Límites**: barras de 5 horas y semana con marca de ritmo y, si vas a agotar las 5 horas, cuándo.
- **Pie**: respuestas, tokens y proyectos de hoy, y tu racha.
- **Aviso** a pantalla completa cuando una sesión espera tu respuesta (con sonido, si está activado).

## Controles

| Gesto | Efecto |
|---|---|
| Tocar el texto bajo la mascota | Cambia de mascota: Chamy (llama), Mimo (gato), Bit (robot) o Luna (astronauta) |
| Tocar la mascota | Reacciona |
| Mantener el dedo sobre la mascota | Demostración de todas las animaciones |
| Tocar una fila de sesión / la ficha | Fija esa sesión en la ficha / la suelta |
| Tocar el nombre del modelo | Cambia el brillo |
| Botón «sonido» (arriba a la derecha) | Activa o silencia el aviso |

La pantalla se apaga a los 10 minutos sin el PC y se enciende al tocarla.

## Volver a la versión original

Carga la copia de seguridad del paso 2:

```
python -m esptool --port PUERTO --baud 230400 write-flash 0 copia-original.bin
```
