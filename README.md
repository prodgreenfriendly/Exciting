# Exciting

Enhancer / saturador multibanda VST3 para Windows de 64 bits, pensado para FL Studio 24.
Inspirado en la idea de Wavesfactory Spectre; código y algoritmos propios, sin relación con Wavesfactory.

## Instalar
1. Copia la carpeta `Exciting.vst3` en `C:\Program Files\Common Files\VST3\`.
2. En FL Studio: Options > Manage plugins > Find installed plugins.
3. Añade **Exciting** en un slot de efectos del mixer.

## Uso
- Los mandos Grave…Aire añaden de 0 a +15 dB de realce con armónicos. A 0 dB el sonido no cambia.
- Gráfico: arrastra un punto (frecuencia y ganancia), rueda del ratón (Q), doble clic (activar/desactivar).
- Mandos: arrastra en vertical; Shift para ajuste fino; doble clic restaura.
- Por banda: algoritmo (10 de saturación + Clean) y canal (Stereo, Left, Right, Mid, Side).
- Modo Sutil / Medio / Agresivo, De-énfasis (atenúa el realce de la señal saturada),
  Mezcla, Entrada, Salida, Bypass, HQ (Off / 4x / 16x) y presets.

## Cómo funciona
EQ paralela → se resta la señal seca → se satura solo esa diferencia → se suma a la seca.

## Compilar
    cmake -B build -A x64
    cmake --build build --config Release
    ctest --test-dir build -C Release

El resultado queda en `build/out/Exciting.vst3`. GitHub Actions hace lo mismo en cada push.

Terceros: VST3 SDK (MIT, Steinberg), fuente Permanent Marker (Apache 2.0).
