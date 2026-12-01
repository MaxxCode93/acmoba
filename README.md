# FluxCopy (`cu.maxwell.fluxcopy`)

Motor de transferencia ultrarrápido Móvil ↔ PC diseñado desde cero para reemplazar MTP/WPD con **copias paralelas reales**, streaming binario sin overhead (`FLX1`) y verificación de integridad **xxHash64 al vuelo**.

## Estructura del repositorio

- `Android/` — Aplicación Android **FluxCopy** (`cu.maxwell.fluxcopy`) en **Kotlin + Jetpack Compose + NIO `FileChannel` + `DirectByteBuffer`**.
- `Windows/` — Aplicación de escritorio Windows **FluxCopy** en **C++20 + Qt 6** (CMake, compilación estática single-`.exe`, MSVC/MinGW, 5 superficies, temas Sistema/Claro/Oscuro).
- `protocol/PROTOCOL.md` — Especificación binaria byte-a-byte del protocolo `FLX1`.
- `tools/fluxcopy_client.py` — Cliente CLI en Python 3 (sin dependencias externas) para probar y automatizar el protocolo `FLX1` con múltiples hilos paralelos desde Windows/Linux/macOS.

## Capacidades clave implementadas en FluxCopy

- **Protocolo binario propio `FLX1` sobre TCP:** soporta 1 sesión de control + $N$ conexiones `DATA_WORKER` paralelas simultáneas (tanto por **cable USB via `adb forward`** como por **USB Tethering** o **Wi-Fi 5/6**).
- **Acceso directo al almacenamiento (`MANAGE_EXTERNAL_STORAGE`):** opera con `RandomAccessFile` / `FileChannel` y `ByteBuffer.allocateDirect` (512 KB – 4 MB), evitando el cuello de botella de SAF/MediaStore.
- **xxHash64 puro en streaming al vuelo:** valida la integridad de cada byte transferido sin hacer una segunda lectura de disco.
- **Modo ráfaga (`PULL_BATCH` / `PUSH_BATCH`):** transfiere miles de archivos pequeños en un único stream continuo sin latencia por archivo.
- **Índice instantáneo (`SCAN_TREE`) y hash parcial (`PARTIAL_HASH`):** indexa miles de archivos en milisegundos en el teléfono y calcula hash rápido `[64 KB iniciales + 64 KB finales + tamaño]`.
- **Resiliencia:** reanudación exacta por byte (`offset/length`), escritura segura en `.fluxcopy.part` con renombrado atómico, pre-asignación de espacio (`setLength`), preservación real de `mtime`, `WakeLock` + `WifiLock` en `ForegroundService` (`dataSync`), y descubrimiento automático mDNS (`_fluxcopy._tcp.`).
- **Benchmark UFS/eMMC integrado:** mide la velocidad real de lectura, escritura y xxHash64 del dispositivo.

## Cómo compilar la App Android

1. Abre la carpeta `Android/` en **Android Studio** con JDK 17 (usa **Gradle 9.8.0**, **AGP 9.4.1**, **Kotlin 2.4.20** y **SDK 37** configurados en `Android/gradle/libs.versions.toml`).
2. Android Studio usará tu caché local de Gradle para sincronizar y podrás compilar o instalar directamente en tu teléfono (`Run` o `Build APK`).
   *(Si prefieres consola y tienes Gradle instalado: `cd Android && gradle wrapper && ./gradlew assembleDebug --offline`.)*
3. Al abrir **FluxCopy** en el teléfono, concede el permiso **"Acceso a todos los archivos"** y presiona **Iniciar FluxCopy** (o deja que Windows la inicie automáticamente por ADB).

## Cómo compilar la App Windows (Qt 6 Estático + C++20)

### Con MSVC (Developer PowerShell for VS)
```powershell
cmake -S Windows -B Windows/build -G "Ninja" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="C:\Qt\6.x-static-msvc"
cmake --build Windows/build --config Release
```

### Con MinGW (opcional)
```powershell
cmake -S Windows -B Windows/build-mingw -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="C:\Qt\6.x-static-mingw" -DFLUXCOPY_STATIC_MSVC_RUNTIME=OFF
cmake --build Windows/build-mingw -j
```

*(Opcional) Para generar el ejecutable con tests unitarios C++20 del core (`XxHash64`, `FLX1`, `AdaptiveScheduler`): añade `-DFLUXCOPY_BUILD_TESTS=ON`.*

## Prueba rápida desde Windows por cable USB (sin límite de 1 copia)

1. Conecta el celular con **Depuración USB** activada y ejecuta en Windows (reemplaza el puerto si la app muestra otro en pantalla):
   ```powershell
   adb forward tcp:39876 tcp:39876
   ```
2. Prueba listar raíces, escanear o copiar una carpeta completa en **4 hilos paralelos** (o añade `--adb` para que configure `adb forward` automáticamente):
   ```powershell
   python tools/fluxcopy_client.py --adb roots
   python tools/fluxcopy_client.py --host 127.0.0.1 scan /storage/emulated/0/DCIM
   python tools/fluxcopy_client.py --host 127.0.0.1 pull-dir /storage/emulated/0/DCIM/Camera ./BackupCamera --workers 4
   ```
