# FluxCopy — Contexto Completo del Proyecto y Brief de Diseño UI (Windows Desktop)

Este documento resume todo lo construido, verificado y planificado hasta el momento en **FluxCopy**, pensado para pasarlo directamente a una IA de diseño UI/UX y generar el diseño visual definitivo de la **aplicación de escritorio para Windows (Qt 6)**.

---

## 1. Visión General del Proyecto

**FluxCopy** es un ecosistema propio (App Android + App Windows) creado desde cero para sustituir por completo el protocolo lento y secuencial **MTP/WPD** de Windows al copiar archivos hacia y desde teléfonos Android.

- **Repositorio / Paquete Android:** `cu.maxwell.fluxcopy`
- **Protocolo binario propio:** **`FLX1`** sobre TCP (reemplaza MTP y HTTP tradicional).
- **Tecnología elegida para Windows:** **C++20 + Qt 6 (compilado estático en `.exe` portable)** con CMake (`MSVC` / `MinGW`), integración nativa Win32 (DWM Mica/Acrylic, Bandeja del sistema, Registro de menú contextual del Explorador sin requerir Administrador, Named Pipes para instancia única).

---

## 2. Lo que YA está construido y probado en Android (`Android/`)

### 2.1. App Android (`Android/` — Kotlin + Jetpack Compose + NIO)
- **Nombre e ID:** `FluxCopy` (`cu.maxwell.fluxcopy`), `minSdk = 26`, `compileSdk = 37`, `targetSdk = 37`, Gradle `9.8.0`, AGP `9.4.1`, Kotlin `2.4.20`.
- **Icono personalizado:** emblema geométrico propio en degradado cian/menta (`#00F5B8` → `#00E5FF` → `#0EA5E9`) representando una **"F"** formada por carriles paralelos de transferencia sobre fondo oscuro obsidian (`#13233E` → `#050811`).
- **Motor de disco ultrarrápido (`FastFileEngine` + `StorageInspector`):**
  - Acceso directo al sistema de archivos mediante `MANAGE_EXTERNAL_STORAGE` + `RandomAccessFile` / `FileChannel` + `ByteBuffer.allocateDirect` (bloques configurables de `512 KB`, `1 MB`, `2 MB`, `4 MB`).
  - **Sin pasar por SAF/MediaStore** durante la lectura/escritura.
  - Pre-asignación de espacio (`setLength`), archivos temporales seguros `.fluxcopy.part` con renombrado atómico, preservación real de `mtime` en milisegundos, indexación por lotes en Galería (`MediaScannerConnection`).
- **Protocolo binario `FLX1` (`protocol/PROTOCOL.md`) — Puerto por defecto `39876` (con fallback automático si está ocupado):**
  - **Conexiones persistentes paralelas:** 1 conexión `CONTROL` + $N$ conexiones `DATA_WORKER` simultáneas (`1–16` hilos).
  - **Operaciones implementadas:**
    - `PING` (`0x01`)
    - `LIST_ROOTS` (`0x02`): almacenamiento interno, tarjetas SD externas y accesos rápidos (`DCIM`, `Pictures`, `Download`, `Documents`, `Movies`, `Music`) con espacio libre y total.
    - `SCAN_TREE` (`0x03`): indexado recursivo binario instantáneo ejecutado en el propio móvil (excluyendo opcionalmente `.thumbnails`, `.trashed-*` y ocultos).
    - `STAT` (`0x04`), `MKDIR` (`0x05`), `DELETE` (`0x06`), `RENAME_MOVE` (`0x07`).
    - `PARTIAL_HASH` (`0x08`): `xxHash64` sobre los primeros 64 KB + últimos 64 KB + tamaño del archivo (detección de cambios en microsegundos).
    - `FULL_HASH` (`0x09`): `xxHash64` completo al vuelo.
    - `PULL_FILE` (`0x10`) y `PUSH_FILE` (`0x11`): streaming en bruto continuo con soporte de `offset`/`length` (reanudación exacta por byte y descarga multi-rango) + verificación `xxHash64` al vuelo sin doble lectura.
    - `PULL_BATCH` (`0x12`) y `PUSH_BATCH` (`0x13`): **modo ráfaga** que empaqueta miles de archivos pequeños en un único stream continuo sin latencia por archivo.
    - `CLIPBOARD_GET` (`0x20`) / `CLIPBOARD_SET` (`0x21`): puente de portapapeles PC ↔ Móvil.
    - `DEVICE_METRICS` (`0x22`): batería %, estado de carga, temperatura en décimas de °C, espacio libre, workers activos, RX/TX bytes/s en vivo.
    - `MEDIA_SCAN` (`0x23`).
- **Resiliencia y Red:**
  - `ForegroundService` (`dataSync`) con `PARTIAL_WAKE_LOCK` + `WifiLock` (`WIFI_MODE_FULL_LOW_LATENCY`).
  - Descubrimiento automático mDNS (`_fluxcopy._tcp.`).
  - Seguridad: PIN rotativo de 6 dígitos para Wi-Fi / USB Tethering, y confianza configurable para túnel USB (`127.0.0.1` via `adb forward`).
  - Benchmark local UFS/eMMC + `xxHash64` integrado en la app Android.
- **Resultado de prueba real realizada en dispositivo físico:**
  - Equipo: `motorola moto g51 5G` (USB 2.0) usando el cliente de prueba Python (`tools/fluxcopy_client.py`).
  - `143 archivos (392.57 MB)` copiados en `28.45s` (`13.80 MB/s`) abriendo sockets por archivo desde Python; la app nativa C++/Qt con conexiones persistentes y modo ráfaga `PULL_BATCH` apuntará a saturar el ancho de banda real del bus USB (`~30–38 MB/s` en USB 2.0 y `150–400+ MB/s` en USB 3.x).

### 2.2. Ajuste pendiente en Android (al empezar la parte Windows)
- Se añadirá arranque remoto seguro para ADB (`ACTION_REMOTE_START`) y el opcode **`0x24 ENGINE_SHUTDOWN`** + bandera `startedByPc` / `startedManually`:
  - **Regla estricta de ciclo de vida:** si Windows lanzó la app Android en segundo plano para copiar, Windows la cierra al terminar la tarea; si el usuario la abrió manualmente en el teléfono, Windows **nunca** la cierra.

---

## 3. Requisitos Funcionales y de UX para la App Windows (Lo que la UI debe resolver)

La aplicación de Windows NO debe verse genérica ni básica. Buscamos una **estética personalizada, moderna, elegante, fluida, con profundidad visual (capas translúcidas/Mica/Glass, micro-interacciones, sombras limpias, animaciones suaves, iconografía coherente con el logo FluxCopy)**.

### Superficie 1: Bandeja del Sistema (`System Tray Flyout`)
La app vive residente en la bandeja del sistema con mínimo consumo:
- **Lista dinámica de dispositivos detectados (soporte multi-dispositivo simultáneo):**
  - Dispositivos por **USB ADB** (nombre del modelo, estado, espacio libre).
  - Dispositivos por **USB Tethering** o **Wi-Fi (mDNS `_fluxcopy._tcp.`)** (indicando si requiere PIN).
  - Dispositivos USB conectados **sin la app instalada** (badge de advertencia + acción rápida *"Instalar FluxCopy"*).
- **Acciones por dispositivo:**
  - *Abrir Explorador*: abre una **ventana independiente de Explorador** para ese móvil (se pueden tener **2 o más celulares abiertos simultáneamente**, cada uno en su propia ventana).
  - *Enfocar ventana* si ya está abierta (mostrando cuántas tareas tiene en curso).
  - *Enviar portapapeles PC → Móvil / Leer portapapeles*.
- **Opciones rápidas de sistema en bandeja:**
  - Toggle **Iniciar automáticamente con Windows**.
  - Toggle **Menú contextual en Explorador de Windows ("Enviar con FluxCopy")**.
  - Acceso a **Ajustes globales** y **Salir**.

### Superficie 2: Ventana de Explorador por Dispositivo (Multi-Ventana)
Cada dispositivo abierto tiene su ventana completa con:
1. **Cabecera / Barra de estado del dispositivo:**
   - Logo + Modelo del teléfono (`motorola moto g51 5G`).
   - Badge animado de transporte y puerto (`USB ADB · 39876`, `Wi-Fi 6 · 192.168.1.44`, `USB Tethering`).
   - Indicador del ciclo de vida del servicio (`Auto-lanzado por PC` vs `Iniciado manualmente en móvil`).
   - Telemetría de hardware en tiempo real: **Batería %**, **Temperatura °C**, **Espacio libre**.
2. **Barra de herramientas y navegación:**
   - Botones Atrás / Adelante / Subir nivel / Refrescar.
   - **Breadcrumb interactivo y editable** (`/storage/emulated/0/DCIM/Camera`).
   - **Buscador instantáneo** en el árbol indexado (`SCAN_TREE`).
   - Cambio de vista: **Lista detallada ↔ Cuadrícula**, y toggle opcional de **Vista Dual (Panel PC ↔ Panel Móvil)** para sincronizaciones.
   - Botones de acción: *Subir archivos/carpetas*, *Nueva carpeta*, *Portapapeles PC ↔ Móvil*, *Perfiles de Sync*.
3. **Panel Lateral (Sidebar):**
   - Volúmenes detectados (`Almacenamiento Interno`, `Tarjeta SD` si existe).
   - Accesos rápidos (`Cámara DCIM`, `Imágenes`, `Descargas`, `Documentos`, `Videos`, `Música`).
   - Indicador visual de capacidad usada/libre del teléfono.
   - Lista compacta de otros dispositivos conectados para cambiar o abrir otra ventana en 1 clic.
4. **Área Central de Archivos:**
   - Columnas/datos: Nombre + icono por tipo, Tamaño, Fecha real (`mtime`), Estado de verificación/sync.
   - **Drag & Drop bidireccional real** con el Explorador de Windows (soltar archivos/carpetas desde Windows para subir en paralelo, o seleccionar y arrastrar hacia Windows).
   - Menú contextual de archivo/carpeta: *Copiar a PC*, *Mover/Renombrar*, *Eliminar*, *Calcular xxHash64 / Partial Hash*, *Propiedades*.
5. **Panel Inferior Desplegable — "Cola Turbo & Monitor de Hilos":**
   - Velocidad agregada en vivo (`MB/s`), progreso global, tiempo restante estimado (ETA), archivos completados/totales, indicador de verificación **`xxHash64 ✓`**.
   - **Gráfica sparkline en tiempo real** del throughput.
   - **Visualización de hilos paralelos activos** (`Hilo #1..#N`), diferenciando archivos grandes en streaming vs lotes en **Modo Ráfaga (`BATCH`)**.
   - Controles: *Pausar / Reanudar*, *Cancelar*, *Límite de velocidad* (útil en Wi-Fi), *Política de conflictos*, y pestañas de *En curso / Historial / Fallidos (con reintentar)*.

### Superficie 3: Tarjeta Compacta de Transferencia (Menú Contextual de Windows)
Se muestra cuando el usuario hace **clic derecho en el Explorador de Windows → *"Enviar con FluxCopy"*** (soporta selección múltiple agrupada en un único lote):
- Si hay más de un dispositivo conectado (o el usuario quiere elegir ruta destino rápida como `/Download`, `/Documents`, `/DCIM` o última carpeta usada), ofrece un **selector rápido limpio** antes de lanzar.
- Durante la copia muestra una **tarjeta flotante compacta y elegante** (estilo copia dedicada de alto rendimiento, sin tener que abrir el explorador completo):
  - Origen → Destino, velocidad grande en `MB/s`, barra de progreso principal, mini sparkline, ETA.
  - Botón *"Más detalles"* expandible para ver los hilos paralelos y la lista de archivos con estado `xxHash64 ✓`.
  - Diálogo limpio de **Resolución de conflictos** cuando aplica (*Omitir si es idéntico por Partial Hash*, *Sobrescribir si es más reciente*, *Renombrar*, *Aplicar a todos*).
  - Indicador de auto-cierre: *"Detendrá la app Android al finalizar (lanzada por PC)"*.

### Superficie 4: Asistente de Dispositivo Nuevo / Instalación ADB y Emparejamiento PIN
1. **Cuando un teléfono USB no tiene `cu.maxwell.fluxcopy` instalada:**
   - Opción principal (1 clic): **Instalar automáticamente vía ADB** (`adb install -r FluxCopy.apk`) con barra de progreso y apertura guiada.
   - **Plan B (Fallback si ADB falla por restricciones de fabricante como Xiaomi/MIUI/Oppo):**
     - Botón directo para copiar el APK por `adb push` a `/sdcard/Download/FluxCopy.apk` + pasos numerados claros para instalar manualmente y conceder *"Acceso a todos los archivos"*, más botón *"Volver a comprobar"*.
2. **Emparejamiento por Wi-Fi / USB Tethering:**
   - Modal moderno para ingresar el **PIN de 6 dígitos** mostrado en la app Android, con opción de recordar el dispositivo.

### Superficie 5: Ajustes y Perfiles de Sincronización
- **Rendimiento:** workers paralelos por defecto (`1–16`), umbral de Modo Ráfaga (`< 2 MB`), tamaño de buffer I/O, verificación `xxHash64` al vuelo, preservación de `mtime`, límite de velocidad opcional.
- **Reglas y Exclusiones:** ignorar `.thumbnails`, `.trashed-*`, archivos ocultos; opción de auto-organizar fotos/videos por fecha (`YYYY/MM`).
- **Sistema Windows:** autoinicio, registrar/quitar menú contextual de Windows Explorer, ubicación de `adb.exe` (autodetección + manual), carpeta de descargas por defecto.
- **Perfiles de Smart Sync:** guardar pares `Carpeta PC ↔ Carpeta Móvil` para sincronizar cambios en 1 clic usando `PARTIAL_HASH`.

---

## 4. Restricciones Técnicas para Guiar el Diseño (Qt 6 C++20)

Para que el diseño visual pueda implementarse con fidelidad 1:1 en **Qt 6 (Widgets custom con `QPainter` / QSS / DWM Win11 o QtQuick/QML)** sin dependencias web pesadas:
1. **Estética recomendada:** Dark Glass / Windows 11 Mica-Acrylic (`#070B14` base, superficies `#101829` / `#162035` con bordes sutiles luminosos `1px`, acentos **Cian `#00E5FF`** y **Menta `#00F5B8` / `#64FFDA`**, tipografía `Segoe UI Variable` + monoespaciada `Cascadia Code`/`Consolas` para tamaños, velocidades y hashes).
2. **Efectos totalmente factibles en Qt 6 nativo:**
   - Translucidez Mica/Acrylic de la ventana principal via Win32 `DwmSetWindowAttribute`.
   - Sombras suaves (`QGraphicsDropShadowEffect` / gradientes), bordes con gradiente, barras de progreso animadas, gráfica de velocidad suavizada con `QPainterPath`, transiciones de altura/opacidad con `QPropertyAnimation`, iconos vectoriales SVG (`Qt6::Svg`).
3. **Qué pedirle a la IA de diseño:**
   - Diseño completo de las **5 superficies** (Flyout de Bandeja, Explorador Multi-Ventana con Cola Turbo y modo Dual opcional, Tarjeta Compacta de Menú Contextual, Asistente ADB / PIN, y Ajustes/Sync).
   - Sistema de diseño exacto: **paleta hex, radios de borde, tipografía, espaciados, estados hover/selected/disabled/error y especificaciones de layout** (o código visual HTML/CSS/QML/Figma-spec que sirva como referencia pixel-accurate para implementarlo en Qt 6).
