# TAPDAW
**DAW creado por TAPELAB.** Código e interfaz propios, escritos desde cero en C++ con [JUCE](https://juce.com).

## Versión 0.3
### Plugins externos (VST3)
- **Options → Plugins…**: lista de plugins instalados. Pulsa **Actualizar listado** para escanear (VST3). Los plugins que
  aparecen por primera vez en ese escaneo salen en **amarillo**. La lista se guarda para la próxima vez.
- Los plugins se usan como **instrumentos** (en el channel rack) o como **efectos** (en el mezclador).
- Su estado (presets/ajustes) se guarda dentro del proyecto `.tapdaw`.

### Ventanas flotantes (botones en la barra superior: channel rack, piano roll, mezclador)
Se pueden **mover** por todo el programa (arrastra la barra de título), **ampliar** (arrastra los bordes o el botón □),
**minimizar** a la barra de título y **cerrar**. Los botones de la barra se encienden y apagan con ellas.

- **Channel rack** (estilo FL Studio): una fila por instrumento/plugin. LED (silenciar), volumen, panorama, casilla del
  canal del mezclador al que se envía, y 16 pasos por compás. Si dibujas notas en el piano roll, en lugar de los pasos se ve
  una miniatura de esas notas. **Clic en el nombre** = abre el plugin. **Clic derecho en el nombre** = piano roll, renombrar,
  reemplazar, eliminar. El **«+»** del final añade un sintetizador, un sonido de batería o un plugin instalado (hasta 100 canales).
- **Piano roll** (estilo FL Studio): notas, rejilla 1/4–1/32, zoom, **barras de desplazamiento** en los dos sentidos y un
  **panel de velocidad** debajo para editar la velocidad de cada nota.
- **Mezclador** (estilo FL Studio, sin colores): master + 64 inserts con fader, panorama, silenciar y solo. Doble clic o clic derecho en la
  cabecera de un insert = **color** y nombre. A la derecha, **10 efectos/plugins por insert**: el **orden cambia el sonido**
  (arrastra para reordenar; clic derecho para más opciones). Efectos integrados: Filtro, Ecualizador, Compresor,
  Distorsión, Delay, Reverb y Chorus.

### Playlist
- Empieza con **1 pista**; el cuadro «pistas» (arriba a la izquierda) permite hasta **200**. Barras de desplazamiento
  arriba/abajo e izquierda/derecha.
- Cada pista: **color** (clic en la cabecera), **M** silenciar, **S** solo (silencia todas las demás) y **●** armar para grabar.
  Clic en la cabecera también permite elegir a qué insert del mezclador va el audio de esa pista.
- Doble clic en un carril vacío: coloca el patrón actual. Arrastra samples desde el explorador.

### Grabar con una interfaz de audio
Arma una pista (●), pulsa el botón rojo de la barra, toca, y pulsa **Stop**. El clip aparece en la pista (con la latencia
de la interfaz compensada) y el WAV se guarda en `Documentos\TAPDAW\Grabaciones`.

### Audio (Options → Audio…)
- **Interfaz**: controlador (driver), dispositivo, entradas/salidas, frecuencia, tamaño del búfer y latencia.
- **Controlador**: controladores MIDI externos (activar/desactivar), monitor de actividad y retraso. El teclado MIDI toca el
  canal seleccionado en el channel rack.

### Inicio
El disco de vinilo gira (rápido a la derecha, lento a la izquierda) y suena el sonido de inicio **una sola vez**.

## Instalador
GitHub genera `TAPDAW-Setup.exe`: asistente en español/inglés que pregunta en qué carpeta instalar.

## Compilar con GitHub
1. Sube esta carpeta a un repositorio de GitHub.
2. En **Actions**, el workflow *Build TAPDAW* compila con MSVC + Ninja, prueba el motor de audio y crea
   `TAPDAW-Setup` (instalador) y `TAPDAW-portable` (el .exe suelto).

## Pruebas del motor de audio
`tests/test_core.cpp` prueba efectos, instrumentos, mezcla, el orden de los efectos, 100 canales + 64 inserts y la grabación
sin necesitar JUCE: `g++ -std=c++17 -O1 -fsanitize=address,undefined -ISource/Core tests/test_core.cpp -o test_core && ./test_core`

## Notas
- Plugins: solo VST3. No se envía la información de tempo/posición a los plugins (los plugins con sincronización al tempo
  funcionarán con su tempo propio).
- ASIO necesita el SDK de Steinberg (no se incluye). Con interfaces de audio usa los modos «Windows Audio (Exclusive /
  Low Latency)» o instala ASIO4ALL.
- Para ahorrar RAM los samples se guardan en 16 bits; los instrumentos integrados no usan samples.

## Estructura
```
Source/Core/        motor de audio sin JUCE (Dsp, Effects, Instrument, EngineCore, Wav)
Source/Main.cpp     arranque, pantalla de inicio con sonido y ventana
Source/MainComponent.h   une todo; plugins, grabación, proyectos
Source/Engine.h  PluginHost.h     dispositivo de audio / MIDI / plugins VST3
Source/FloatingPanel.h  ChannelRackPanel.h  PianoRollPanel.h  MixerPanel.h
Source/PlaylistView.h  BrowserPanel.h  TransportBar.h  PluginsWindow.h  AudioSettingsWindow.h
installer/TAPDAW.iss    instalador (Inno Setup)
```
