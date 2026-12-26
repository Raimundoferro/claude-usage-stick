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
| `crowpanel7/anim/<mascota>/` | Fotogramas PNG de cada mascota (`chamy`, `astronauta`, `gato`, `robot`) |
| `crowpanel7/tools/mkanim.py` | Convierte los PNG de las mascotas elegidas en `anim/mascotas.bin`, que va a la flash |
| `crowpanel7/tools/cambiar-mascotas.py` | Convierte y carga en la pantalla las dos mascotas que elijas |
| `companion/chispa.py` | Programa del PC; detecta la pantalla por USB y le envía los datos |
| `companion/agents.py` | Lee los subagentes de cada sesión: tarea, consumo y coste |
| `companion/extras.py` | Git, lista de tareas, última petición, actividad del día y racha |
| `companion/statusline.js` | Barra de estado de Claude Code; guarda los datos que lee `chispa.py` |

### 1. Comprobaciones

- Confirma con la persona que la placa es la CrowPanel Advance 7" y mira la revisión impresa detrás.
- Hacen falta Python 3 y Node.js. `pip install platformio esptool pyserial`
- Busca el puerto serie (VID:PID USB `1A86:7522`) y ejecuta `python -m esptool --port PUERTO flash-id`. Debe ser un ESP32-S3 con 16 MB de flash. Si no, detente.

### 2. Copia de seguridad

Guarda la imagen original por si la persona quiere volver atrás. Lee la flash con velocidad baja (`--baud 230400`) y, si falla con «Corrupt data», por bloques de 1 MB (`read-flash DIRECCIÓN 0x100000 bloque.bin`). Compruébala al final con `verify-flash`. Guárdala fuera del repositorio.

### 3. Cargar el firmware y las animaciones

Si `chispa.py` está en marcha, deténlo antes. Desde la carpeta `crowpanel7`:

```
python -m platformio run -t upload --upload-port PUERTO
python tools/cambiar-mascotas.py gato robot
```

El primer comando carga el programa y una tabla de particiones nueva, con una zona de 12,9 MB para las animaciones. El segundo convierte las dos mascotas que le indiques, las graba ahí y tarda unos tres minutos. A mano serían `python tools/mkanim.py gato robot` y `python -m esptool --port PUERTO --baud 230400 write_flash 0x310000 anim/mascotas.bin`. La primera compilación descarga las herramientas y tarda varios minutos. Si una carga se corta, repítela. Si faltan las animaciones, la pantalla muestra «Faltan las animaciones».

### 4. Barra de estado, programa del PC y arranque

Igual que los pasos 5 y 6 de [INSTALAR.md](INSTALAR.md). `chispa.py` detecta sola la pantalla de 7"; si también hay una T-Display conectada, alimenta las dos.

### 5. Verificación

La pantalla debe mostrar el panel con el modelo en uso y los límites. Si arriba pone «sin enlace con el PC», `chispa.py` no está enviando datos.

## Qué se ve

- **Pestañas** (abajo): Panel, Agentes, Semana (historial de 7 días y ritmo) y Reloj.
- **Mascota** (izquierda; Chamy, astronauta, gato o robot, dos cargadas a la vez): 19 animaciones. Según lo que hace Claude: piensa, programa, ejecuta, lee, busca, usa agentes, responde, espera, termina o se marea con un error. Según el estado: caché fría, contexto casi lleno o al límite, cerca del límite de uso, logro desbloqueado (los de Claude Launcher, si lo tienes) y cuando lo tocas. El cuerpo cambia de color (rojo, violeta, azul) según se enfría la caché.
- **Agentes** (pestaña): los subagentes de Claude Code de tus sesiones abiertas, con su tipo, su tarea, el proyecto y el modelo, qué hacen ahora, cuánto llevan, los tokens (sin contar la caché leída) y el coste equivalente. Los que terminan se quedan 10 minutos con una marca. En la ficha de la sesión aparece «· 3 agentes» mientras corren.
- **Ficha de la sesión**: rama de git y archivos sin commit, tu petición o la tarea en curso, duración, líneas y coste equivalente.
- **Límites**: barras de 5 horas y semana con marca de ritmo y, si vas a agotar las 5 horas, cuándo.
- **Pie**: respuestas, tokens y proyectos de hoy, y tu racha.
- **Aviso** a pantalla completa cuando una sesión espera tu respuesta (con sonido, si está activado).

## Controles

| Gesto | Efecto |
|---|---|
| Tocar la mascota | Reacciona |
| Mantener el dedo sobre la mascota | Demostración: pasa por las 19 animaciones, con su nombre |
| Tocar una fila de sesión / la ficha | Fija esa sesión en la ficha / la suelta |
| Tocar el texto bajo la mascota | Cambia a la otra mascota cargada |
| Tocar el nombre del modelo | Cambia el brillo |
| Botón «sonido» (arriba a la derecha) | Activa o silencia el aviso |

La pantalla se apaga a los 10 minutos sin el PC y se enciende al tocarla.

## Volver a la versión original

Carga la copia de seguridad del paso 2:

```
python -m esptool --port PUERTO --baud 230400 write-flash 0 copia-original.bin
```
