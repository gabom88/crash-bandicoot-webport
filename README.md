# Crash Bandicoot web port by Bardock #

El *Crash Bandicoot* original de PlayStation (1996), funcionando en el navegador.
Está construido sobre [C1](#sobre-c1-la-descompilación), una descompilación del
juego en C, compilada a WebAssembly con Emscripten y dibujada con WebGL. Encima,
el port añade un launcher, controles táctiles, mandos, una memory card virtual,
una app instalable que funciona sin conexión y una serie de mods de juego.

**Jugar:** https://gabom88.github.io/crash-bandicoot-webport/\
**Repositorio:** https://github.com/gabom88/crash-bandicoot-webport

> Proyecto de fans, no oficial. No contiene datos del juego: necesitas tu propia
> copia (disco NTSC-U, SCUS-94900). Crash Bandicoot y sus personajes pertenecen
> a sus dueños.

<p align="center"><img src="doc/img/launcher-desktop.png" width="760" alt="El launcher en un ordenador"></p>
<p align="center">
  <img src="doc/img/launcher-phone.png" width="230" alt="El launcher en un móvil">
  <img src="doc/img/launcher-mods.png" width="520" alt="Mods en el launcher">
</p>
<p align="center"><img src="doc/img/launcher-keys.png" width="520" alt="Teclado y mandos"></p>


### Save states

Guarda y carga la partida en cualquier momento: **F5** guarda, **F9** carga (se cambian en *Keyboard and gamepads*), o desde el menú de pausa. El **autosave** guarda cada 10 segundos (interruptor en el menú de pausa). Al pulsar Play, si hay un save state, el launcher pregunta si quieres continuar; si eliges *New game*, el autosave arranca apagado para no sobrescribirlo.

## Contenido ##

- [Cargar el juego](#cargar-el-juego)
- [Launcher](#launcher)
- [Controles](#controles)
- [Durante la partida](#durante-la-partida)
- [Mods](#mods)
- [Memory card](#memory-card)
- [Instalar como app](#instalar-como-app)
- [Compilar](#compilar)
- [Publicar en GitHub Pages](#publicar-en-github-pages)
- [Estructura del proyecto](#estructura-del-proyecto)
- [Créditos](#créditos)

## Cargar el juego ##

La primera vez el juego se guarda dentro del navegador (IndexedDB) y después
arranca sin volver a cargarlo. Hay tres formas de instalarlo:

1. **Download and play**: si la página se publica con los datos del juego en
   `docs/data/`, el juego se descarga en partes pequeñas (unos 20 MB cada una).
   Si se corta la conexión, sigue donde se quedó; cada parte se comprueba
   (SHA-256) y la instalación se puede reintentar, o borrar todo y descargar de nuevo.
2. **Tu imagen de disco**: elige el `.bin` (o `.iso`) del disco NTSC-U; solo se
   copian los archivos de nivel que el juego necesita.
3. **Un ZIP del juego**: un archivo más pequeño, solo con los niveles, práctico
   para móviles. Se crea en un ordenador con el conversor enlazado en la página
   (`tools/pack/make_c1_pack.py`).

En *Advanced* también puedes añadir archivos `.NSF`/`.NSD` sueltos, guardar un
archivo de nivel, quitar el juego del navegador o borrar todo y descargarlo de
nuevo. No se sube nada a ningún sitio.

## Launcher ##

Diseñado a partir de la plantilla
[launcher-bardock](https://github.com/gabom88/launcher-gamepad), en verdes de selva:

- **Play**, con el estado de la instalación y el número de partidas guardadas.
- **Game options**
  - *Skip the logo screens*: directo a la pantalla de título.
  - *Start at*: empezar en cualquier nivel instalado, agrupados por isla
    (N. Sanity, Wumpa y Cortex) con cada fase numerada como en el mapa, y después
    las rondas de bonus, las escenas de la historia y los niveles sin usar que hay
    en el disco (Stormy Ascent, Cave).
  - *Memory card*: copia de seguridad, restaurar y borrar.
  - *Mods* (más abajo).
  - *Advanced*: panel de depuración, datos y archivos del juego.
- **Keyboard and gamepads**: cambiar todas las teclas, incluida la del menú de pausa.
- Instrucciones de instalación para iPhone y Android, y aviso cuando hay una versión nueva.

## Controles ##

| Acción | Teclado (por defecto) | Mando |
| --- | --- | --- |
| Moverse | W A S D | Cruceta / stick izquierdo |
| Saltar (✕) | Espacio | ✕ / A |
| Girar (○) | M | ○ / B |
| □ (girar, o correr con el mod) | N | □ / X |
| △ | B | △ / Y |
| Start | Enter | Start |
| Select | Retroceso | Select |
| L1 / R1 / L2 / R2 | Q / E / 1 / 3 | gatillos |
| Menú de pausa | Esc | — |
| Panel de depuración | F2 | — |

Todas las teclas se pueden cambiar en *Keyboard and gamepads*. Los mandos USB y
Bluetooth funcionan sin configurar nada. En móviles y tablets aparece un mando
en pantalla (cruceta o stick, botones de acción, Start/Select); sus botones se
pueden mover, cambiar de tamaño, hacer transparentes u ocultar, con vibración si
el aparato la tiene.

## Durante la partida ##

El botón en forma de píldora de arriba (o Esc) abre el menú de pausa:

- **Picture**: *Fill* (el motor muestra más escena a los lados, sin estirar),
  *Stretch* (estirar) o el *4:3* original.
- **Resolution**: 1x (la de PlayStation), 2x, 3x, 4x o Auto, con **antialiasing** opcional.
- **Volumen** hasta el 500 %.
- **Adjust screen**: arrastra, pellizca o usa la rueda del ratón para mover y
  cambiar el tamaño del juego; vertical y horizontal guardan su propio ajuste. El
  juego va dentro de un marco, sobre un fondo propio.
- Controles táctiles (auto / siempre / ocultos) y su editor, pantalla completa,
  panel de depuración e informe de errores.
- **Back to the launcher**, tras una confirmación estilo arcade.

La pantalla de título tiene una opción extra, *MORE GAMES*, y el crédito del port
aparece en pequeño dentro de la imagen.

## Mods ##

Se activan en el launcher y se recuerdan en el navegador. Están en
`web/mods.c` y se llaman desde pequeños ganchos en el motor, así que la versión
nativa de PC no cambia.

| Mod | Qué hace |
| --- | --- |
| **Infinite lives** | El contador de vidas nunca baja de 4. |
| **Aku Aku from the start** | Crash empieza cada vida, nivel y checkpoint con 1 o 2 máscaras. |
| **Run with □** | Mantener Cuadrado hace que Crash corra 1,6 veces más rápido; un salto empezado corriendo conserva la velocidad. Cuadrado deja de girar; Círculo sigue girando. |
| **Double jump** | Pulsa ✕ otra vez en el aire para un segundo salto, una vez por salto. |
| **Far view, no fog** | Dibuja más lejos y quita la niebla. |
| **Counters on screen** | Frutas, vidas, cajas y máscaras siempre visibles mientras juegas. |

## Memory card ##

*Save Game* y *Load Game* en la pantalla de título usan una memory card virtual
de 15 ranuras, guardada en el navegador y con el icono propio del juego. El
launcher permite descargar una copia de seguridad y restaurarla (también para
llevar las partidas a otro aparato o a otra dirección).

## Instalar como app ##

La página es una PWA: añádela a la pantalla de inicio y se abre a pantalla
completa y funciona sin conexión una vez instalada. Su icono sale de tus propios
datos del juego (el icono de la memory card). Cuando hay una versión nueva
aparece un aviso *Update*.

- **iPhone / iPad (Safari)**: Compartir → *Añadir a pantalla de inicio* → *Añadir*.
- **Android (Chrome)**: ⋮ → *Instalar app* → *Instalar*.

## Compilar ##

Necesitas [Emscripten](https://emscripten.org) (emsdk):

```bash
source ~/emsdk/emsdk_env.sh
bash web/build.sh
python3 -m http.server 8800 -d build-web/dist
```

Después abre http://localhost:8800. Opciones: `DEBUG=0` para una versión más
ligera sin datos de depuración, `OPT`, `MIDI` y `OUT`. Más detalles en
[doc/web.md](doc/web.md).

Para ofrecer *Download and play*, crea las partes a partir de tu disco y ponlas
en `web/data/` antes de compilar:

```bash
python3 tools/pack/make_c1_pack.py "Crash Bandicoot (USA).bin"
python3 tools/pack/split_pack.py c1-pack.zip
```

## Publicar en GitHub Pages ##

Pages publica `docs/` desde la rama `web-port`:

```bash
DEBUG=0 bash web/build.sh
cp -R build-web/dist/. docs/ && rm -f docs/c1.wasm.map
git add -A docs && git add -f docs/data docs/c1-pack-tool.zip
```

`docs/data/` contiene las partes con los datos del juego; si están ahí, mantén
el repositorio privado.

## Estructura del proyecto ##

| Ruta | Qué es |
| --- | --- |
| `src/` | La descompilación C1 (el motor), con pequeños ganchos `__EMSCRIPTEN__` |
| `src/pc/gfx/gl.c` | Renderizador WebGL: resolución, antialiasing, vista ancha, crédito |
| `src/pc/card.c` | Memory card virtual |
| `web/` | Página (launcher), controles táctiles, descarga, mods (`mods.c`), opción del menú de título (`menulink.c`) y script de compilación |
| `tools/pack/` | Disco → ZIP del juego, división en partes, iconos de la app |
| `docs/` | Versión publicada para GitHub Pages |
| `doc/web.md` | Notas técnicas del port web |

## Créditos ##

- Port web, launcher y mods: [Bardock](https://x.com/bardock_dev).
- Motor: la descompilación C1 (abajo) y sus autores.
- Plantilla del launcher: [gabom88/launcher-gamepad](https://github.com/gabom88/launcher-gamepad).
- Crash Bandicoot © sus dueños. Este proyecto no está afiliado a ellos.

---

## Sobre C1 (la descompilación) ##

Es una descompilación y port nativo a PC del juego *Crash Bandicoot*, en C.

El código está pensado para compilar tanto para PS1 como para PC. Por ahora solo funciona el código específico de PC.

### Estado ###

- **Código:** 100 % portado
- **Funcionalidad:** 95 %

El juego es jugable casi por completo, con unos pocos [problemas](doc/issues.md) pendientes.

### Compilar la versión de PC ###

C1 usa **CMake (3.20+)** como sistema de compilación. El motor depende estrictamente de punteros y aritmética de 32 bits; **por ahora solo se admiten binarios de 32 bits (x86 / i686 / Win32).**

#### Linux (Ubuntu / Debian) ####

En sistemas de 64 bits hace falta una toolchain multilib de 32 bits:
```bash
sudo apt update
sudo apt install cmake build-essential gcc-multilib g++-multilib
```

Y después compila el proyecto:
```bash
make
```

En la raíz hay un `Makefile` que llama a CMake con los argumentos multiarch y la configuración correctos. Por defecto, CMake consulta `dpkg` / `apt-get` durante la configuración para instalar los paquetes necesarios.

#### Windows (Visual Studio 2019 / 2022) ####

> C1 necesita la toolchain **LLVM Clang-CL** (`clang-cl.exe`). **Compilar con MSVC estándar (`cl.exe`) no está soportado por ahora.**

Instala el componente **C++ Clang Compiler for Windows** desde el instalador de Visual Studio (en *Desarrollo para el escritorio con C++*).

1. Abre Visual Studio.
2. Elige **Abrir una carpeta local** y selecciona la carpeta del repositorio.
3. Visual Studio detecta `CMakeLists.txt` y genera la caché del proyecto.
4. Elige **Compilar todo** (`Ctrl+Mayús+B`).

Con paquetes precompilados (`BUILD_DEPS=OFF`), CMake descarga binarios de 32 bits de SDL2 y FluidSynth en `deps/`. Al terminar la compilación, todas las DLL necesarias (SDL2, FluidSynth y sus bibliotecas GLib/Intl) se copian junto a `c1.exe` en la carpeta raíz.

#### Dependencias ####
##### PC #####
- Compiladores C11 y C++17 (GCC, Clang o Clang-CL; `cl.exe` no soportado)
- CMake 3.20 o posterior
- OpenGL 2.0+
- SDL 2 (2.30.x)
- FluidSynth (2.3.x)
- Dear ImGui / cimgui (se descargan y compilan automáticamente)

En Ubuntu/Debian, todas las dependencias se pueden instalar antes (paso opcional antes de `make`):

- **64 bits:**
  ```bash
  sudo dpkg --add-architecture i386
  sudo apt update
  sudo apt install build-essential gcc-multilib g++-multilib libstdc++6:i386 libgl1-mesa-dev:i386 libsdl2-dev:i386 libfluidsynth-dev:i386
  ```
- **32 bits:**
  ```bash
  sudo apt install cmake build-essential libstdc++6 libgl1-mesa-dev libsdl2-dev libfluidsynth-dev
  ```

##### PS1 #####
*(Nota: la compilación para PS1 no funciona por ahora)*
- Psy-Q SDK

#### Opciones de compilación ####

| Opción | Por defecto | Descripción |
| :--- | :--- | :--- |
| `BUILD_DEPS` | `OFF` | Con `OFF`, busca las bibliotecas en el sistema o descarga e instala versiones precompiladas (APT multiarch en Linux, paquetes precompilados en Windows). Con `ON`, descarga y compila SDL2 y FluidSynth desde el código fuente con FetchContent. |
| `BUILD_SHARED_LIBS` | `OFF` | Al compilar las dependencias desde el código (`BUILD_DEPS=ON`), decide si se compilan como bibliotecas dinámicas (DLL/SO) o estáticas. |

### Ejecutar la versión de PC ###

Para ejecutar C1, comprueba que están los archivos del juego y ejecuta el binario desde la carpeta raíz:

- **Linux:** `./c1`
- **Windows:** `c1.exe`

Hacen falta los archivos (`.NSD` y `.NSF`) de un disco de *Crash Bandicoot* de PS1:
1. Están en las carpetas `/S0`, `/S1`, `/S2` y `/S3` del disco.
2. Copia todos los `.NSD` y `.NSF` en la carpeta `streams/`.
3. Cambia los nombres de mayúsculas (`S00000%%.NS[F,D]`) a minúsculas (`s00000%%.ns[f,d]`).

Por defecto el juego arranca en el nivel `25` (secuencia de título y menú principal). Para arrancar en otro nivel, cambia `LID_BOOTLEVEL` en `src/common.h` y vuelve a compilar.

### Controles de la versión de PC ###

#### Mando

| Botón           | Tecla              | Botón           | Tecla              |
| :---            | :---               | :---            | :---               |
| **X**           | <kbd>Z</kbd>       | **L1**          | <kbd>A</kbd>       |
| **Cuadrado**    | <kbd>X</kbd>       | **R1**          | <kbd>S</kbd>       |
| **Círculo**     | <kbd>C</kbd>       | **L2**          | <kbd>Q</kbd>       |
| **Triángulo**   | <kbd>V</kbd>       | **R2**          | <kbd>W</kbd>       |
| **Arriba**      | <kbd>&#8593;</kbd> | **Start**       | <kbd>Enter</kbd>   |
| **Abajo**       | <kbd>&#8595;</kbd> | **Select**      | <kbd>Espacio</kbd> |
| **Izquierda**   | <kbd>&#8592;</kbd> |
| **Derecha**     | <kbd>&#8594;</kbd> |

#### Otros

| Acción                                         | Tecla          |
| :---                                           | :---           |
| **Mostrar/ocultar la GUI del juego**           | <kbd>Esc</kbd> |
| **Dar o quitar el foco del teclado a la GUI**  | <kbd>Tab</kbd> |

### Estructura de C1 ###
Estructura del proyecto, con la descripción de cada archivo.

Hay más documentación en la carpeta `doc`.
```
.
├── doc                      # documentación
│   ├── changelog.md         # historial de cambios
│   ├── issues.md            # problemas conocidos
│   ├── coding.md            # normas de código
│   ├── outline.md           # esquema del juego
│   ├── funcs.md             # descripción de funciones
│   ├── files.md             # descripción detallada de archivos (incompleta)
│   └── memmap.xlsx          # mapa de memoria
├── src                      # código fuente
│   ├── formats              # formatos de entradas [items]
│   │   ├── cvtx.h           # cvtx formatos de items de entradas
│   │   ├── gool.h           # gool formatos de items de entradas
│   │   ├── imag.h           # imag formatos de items de entradas
│   │   ├── inst.h           # inst formatos de items de entradas
│   │   ├── ipal.h           # ipal formatos de items de entradas
│   │   ├── mdat.h           # mdat formatos de items de entradas
│   │   ├── pbak.h           # pbak formatos de items de entradas
│   │   ├── slst.h           # slst formatos de items de entradas
│   │   ├── svtx.h           # svtx formatos de items de entradas
│   │   ├── tgeo.h           # tgeo formatos de items de entradas
│   │   ├── wgeo.h           # wgeo formatos de items de entradas
│   │   └── zdat.h           # zdat formatos de items de entradas
│   ├── pc                   # código específico de PC (no inline)
│   │   ├── gfx              # gráficos de PC
│   │   │   ├── gl.c,h       # backend OpenGL (rasterizado de primitivas 2D)
│   │   │   ├── tex.c,h      # caché de texturas
│   │   │   └── pcgfx.h      # primitivas gráficas
│   │   │── sound            # sonido de PC
│   │   │   ├── audio.c,h    # backend de audio/efectos
│   │   │   ├── midi.c,h     # backend MIDI
│   │   │   ├── util.c,h     # utilidades de conversión SEQ/VAB
│   │   │   └── formats      # formatos de audio y MIDI
│   │   │       ├── psx.h    # formatos SEP, SEQ, VAB y VAG de PSX
│   │   │       ├── sf2.h    # formato soundfont (sf2)
│   │   │       └── smf.h    # formato MIDI estándar
│   │   │── init.c,h         # inicialización de PC (incl. SDL)
│   │   │── math.c,h         # funciones matemáticas en coma fija
│   │   │── pad.c,h          # emulación del mando
│   │   └── time.c,h         # contador de ticks
│   ├── psx                  # código específico de PSX (no inline)
│   │   ├── card.c,h         # memory card
│   │   ├── cdr.c,h          # CD-ROM
│   │   ├── gpu.c,h          # interfaz de la GPU (rasterizado de primitivas 2D)
│   │   ├── init.c,h         # inicialización de PSX
│   │   ├── r3000a.s         # código ensamblador r3000a: las funciones del juego escritas originalmente en ensamblador
│   │   ├── r3000a.c         # equivalentes en C de r3000a.s, para facilitar la lectura
│   │   └── r3000a.h         # cabecera de r3000a.s y r3000a.c
│   ├── common.h             # includes, macros y códigos comunes
│   ├── geom.h               # primitivas geométricas (punto, vector, ángulo, rect, matriz…)
│   ├── globals.h            # globales de GOOL
│   ├── audio.c,h            # motor de audio
│   ├── cam.c,h              # motor de cámara
│   ├── gfx.c,h              # gráficos de alto nivel
│   ├── gool.c,h             # motor de objetos GOOL
│   ├── level.c,h            # estado del nivel y zonas
│   ├── main.c,h             # función main y bucle del juego
│   ├── math.c,h             # funciones matemáticas varias
│   ├── midi.c,h             # motor MIDI/SEQ
│   ├── misc.c,h             # actualización por fotograma de parámetros de shaders
│   ├── ns.c,h               # subsistema de paginación/entradas
│   ├── pad.c,h              # interfaz del mando
│   ├── pbak.c,h             # reproducción de demos
│   ├── slst.c,h             # listas de orden de polígonos
│   ├── solid.c,h            # solidez, colisiones y límites de movimiento
│   ├── title.c,h            # pantalla de título: carga, transiciones y fondos
│   ├── util                 # utilidades
│   │   ├── list.c,h         # lista enlazada genérica
│   │   └── tree.c,h         # árbol genérico
│   └── ext                  # extensiones al código original
│       ├── lib              # bibliotecas
│       │   ├── gui.c        # GUI mínima (capa sobre [c]imgui)
│       │   ├── refl.c       # reflexión de tipos mínima
│       │   └── cimgui       # cimgui e imgui
│       ├── gui.c,h          # GUI dentro del juego
│       ├── refl.c,h         # metadatos de tipos del juego
│       └── disgool.c,h      # desensamblador de GOOL
├── streams                  # datos del juego (archivos .NSD/.NSF)
├── CMakeLists.txt           # script de compilación CMake
├── CMakeSettings.json       # ajustes CMake de Visual Studio
├── Makefile                 # makefile del proyecto
└── README.md                # presentación del proyecto; este archivo
```
