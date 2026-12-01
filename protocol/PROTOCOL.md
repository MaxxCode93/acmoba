# Protocolo Binario FLX1 (FluxCopy High-Speed Wire Protocol)

`FLX1` es un protocolo binario propio sobre **TCP** diseñado específicamente para reemplazar MTP/WPD en transferencias Móvil ↔ PC (Windows/Linux/macOS) tanto por **cable USB (`adb forward` / USB Tethering)** como por **Wi-Fi 5/6/7**.

Principios de diseño:
1. **Cero parsing de texto en el hot-path de datos:** Todos los enteros son **Big-Endian (Network Byte Order)**.
2. **Múltiples workers TCP en paralelo:** El cliente abre `1` conexión `CONTROL` y `N` conexiones `DATA_WORKER` (recomendado: 4–8 para archivos pequeños/medianos, 1–2 para archivos gigantes o multi-rango de un solo archivo).
3. **Streaming directo sin chunk-headers redundantes:** Las transferencias de archivos grandes envían el payload en bruto continuo (`FileChannel` + `DirectByteBuffer`) y cierran con un trailer `xxHash64` calculado al vuelo.
4. **Batch Burst Stream (`PULL_BATCH` / `PUSH_BATCH`):** Empaqueta miles de archivos pequeños en un único flujo continuo sin latencia de ida y vuelta (RTT) por archivo.
5. **Reanudación exacta por byte y sincronización inteligente:** Soporte nativo de `offset/length` y `PARTIAL_HASH` (head 64 KB + tail 64 KB + size).

---

## 1. Handshake Inicial de Conexión

Al abrir cualquier socket TCP hacia el servidor (puerto por defecto `39876`):

### Cliente → Servidor (`HELLO`)
| Campo | Tipo | Tamaño | Descripción |
| :--- | :--- | :--- | :--- |
| `magic` | ASCII | 4 bytes | `"FLX1"` (`0x46 0x4C 0x58 0x31`) |
| `version` | `uint16` | 2 bytes | `1` |
| `role` | `uint8` | 1 byte | `1 = CONTROL`, `2 = DATA_WORKER` |
| `clientCaps` | `uint32` | 4 bytes | Bitmask de capacidades del cliente |
| `clientNameLen` | `uint16` | 2 bytes | Longitud UTF-8 del nombre de PC |
| `clientName` | UTF-8 | N bytes | Nombre del equipo cliente |
| `pinLen` | `uint16` | 2 bytes | Longitud UTF-8 del PIN/token |
| `pin` | UTF-8 | M bytes | PIN numérico (opcional si loopback ADB de confianza) |

### Servidor → Cliente (`WELCOME`)
| Campo | Tipo | Tamaño | Descripción |
| :--- | :--- | :--- | :--- |
| `magic` | ASCII | 4 bytes | `"FLX1"` |
| `status` | `uint8` | 1 byte | `0 = OK`, `1 = ERR_AUTH`, `2 = ERR_VERSION`, `3 = ERR_BUSY` |
| `serverCaps` | `uint32` | 4 bytes | Bitmask de capacidades del servidor |
| `recommendedWorkers` | `uint8` | 1 byte | Workers paralelos recomendados |
| `ioBufferBytes` | `uint32` | 4 bytes | Tamaño óptimo de bloque I/O en bytes (ej. `1048576` = 1 MB) |
| `sdkInt` | `uint16` | 2 bytes | Android API level |
| `totalStorageBytes` | `int64` | 8 bytes | Capacidad total almacenamiento principal |
| `freeStorageBytes` | `int64` | 8 bytes | Espacio libre almacenamiento principal |
| `deviceNameLen` | `uint16` | 2 bytes | Longitud UTF-8 |
| `deviceName` | UTF-8 | K bytes | Modelo/nombre del teléfono |

### Bitmask de Capacidades (`Caps`)
- `0x0001`: `CAP_XXHASH64` (Verificación de integridad xxHash64 al vuelo)
- `0x0002`: `CAP_PARTIAL_HASH` (Hash parcial rápido head+tail)
- `0x0004`: `CAP_RANGE_RESUME` (Offset y longitud arbitrarios)
- `0x0008`: `CAP_BATCH_STREAM` (Transferencia en ráfaga para archivos pequeños)
- `0x0010`: `CAP_MTIME_PRESERVE` (Preservación exacta de `mtime` en ms)
- `0x0020`: `CAP_FILE_MGMT` (Mkdir, Delete, Rename/Move)
- `0x0040`: `CAP_CLIPBOARD` (Puente de portapapeles)
- `0x0080`: `CAP_PREALLOCATE` (Pre-asignación de espacio para evitar fragmentación)
- `0x0100`: `CAP_PC_LIFECYCLE` (Control de ciclo de vida PC auto-lanzado)

---

## 2. Formato General de Mensajes (Tras Handshake)

Cada petición o respuesta de control comienza con un encabezado fijo de **10 bytes**:

| Campo | Tipo | Tamaño | Descripción |
| :--- | :--- | :--- | :--- |
| `opcode` | `uint8` | 1 byte | Código de operación |
| `flags` | `uint8` | 1 byte | Banderas específicas del comando |
| `requestId` | `uint32` | 4 bytes | ID correlativo del cliente |
| `payloadLen` | `uint32` | 4 bytes | Tamaño en bytes del payload inmediato |
| `payload` | bytes | `payloadLen` | Datos binarios del comando |

---

## 3. Opcodes y Cargas Útiles

### `0x01` `PING` / `0x81` `PONG`
- **Req payload:** `clientTimestampMs (int64)`
- **Resp payload:** `clientTimestampMs (int64)` + `serverTimestampMs (int64)`

### `0x02` `LIST_ROOTS` / `0x82`
- **Req payload:** vacío (`0` bytes)
- **Resp payload:** `count (uint16)` seguido de `count` entradas:
  - `idLen (uint16)` + `id (UTF-8)`
  - `labelLen (uint16)` + `label (UTF-8)`
  - `pathLen (uint16)` + `path (UTF-8)`
  - `totalBytes (int64)` + `freeBytes (int64)` + `isRemovable (uint8)`

### `0x03` `SCAN_TREE` / `0x83`
- **Req flags:**
  - `0x01`: incluir archivos ocultos (`.` prefix)
  - `0x02`: incluir carpetas basura (`.thumbnails`, `.trashed-*`)
  - `0x04`: solo nivel actual (no recursivo)
- **Req payload:** `rootPathLen (uint16)` + `rootPath (UTF-8)`
- **Resp:** Envía `0x83` con payload `[status (uint8), totalEntriesHint (uint32)]` e inmediatamente transmite un **stream de entradas**:
  - Por cada entrada:
    - `entryType (uint8)`: `1 = FILE`, `2 = DIR`, `0 = END_OF_TREE`
    - Si `entryType != 0`:
      - `size (int64)`
      - `mtimeMs (int64)`
      - `attrFlags (uint8)` (`0x01 = hidden`, `0x02 = readonly`)
      - `relPathLen (uint16)` + `relPath (UTF-8, usando '/')`

### `0x04` `STAT` / `0x84`
- **Req payload:** `pathLen (uint16)` + `path (UTF-8)`
- **Resp payload:** `status (uint8)` (`0 = OK`, `4 = NOT_FOUND`), `entryType (uint8)`, `size (int64)`, `mtimeMs (int64)`, `canRead (uint8)`, `canWrite (uint8)`

### `0x05` `MKDIR` / `0x85`
- **Req payload:** `pathLen (uint16)` + `path (UTF-8)`
- **Resp payload:** `status (uint8)`

### `0x06` `DELETE` / `0x86`
- **Req flags:** `0x01 = recursive`
- **Req payload:** `pathLen (uint16)` + `path (UTF-8)`
- **Resp payload:** `status (uint8)`, `deletedCount (uint32)`

### `0x07` `RENAME_MOVE` / `0x87`
- **Req flags:** `0x01 = overwrite`
- **Req payload:** `srcLen (uint16)` + `src` + `dstLen (uint16)` + `dst`
- **Resp payload:** `status (uint8)`

### `0x08` `PARTIAL_HASH` / `0x88`
Calcula `xxHash64` sobre `[head 64KB + tail 64KB + size (8B big-endian)]` (si el archivo mide `<= 128 KB`, hace hash de todo el archivo + tamaño).
- **Req payload:** `pathLen (uint16)` + `path (UTF-8)`
- **Resp payload:** `status (uint8)`, `size (int64)`, `mtimeMs (int64)`, `xxhash64 (int64)`

### `0x09` `FULL_HASH` / `0x89`
- **Req payload:** `pathLen (uint16)` + `path (UTF-8)`
- **Resp payload:** `status (uint8)`, `size (int64)`, `xxhash64 (int64)`

### `0x10` `PULL_FILE` *(Celular → PC)* / `0x90`
- **Req flags:** `0x01 = computeXxHash64`
- **Req payload:** `offset (int64)`, `length (int64, -1 = hasta EOF)`, `pathLen (uint16)`, `path (UTF-8)`
- **Resp header `0x90`:** `status (uint8)`, `totalFileSize (int64)`, `transferBytes (int64)`, `mtimeMs (int64)`
- **Si `status == 0`:**
  1. Servidor envía exactamente `transferBytes` en crudo por el socket.
  2. Servidor envía trailer de `9 bytes`: `trailerStatus (uint8, 0 = OK)` + `xxHash64 (int64)`.

### `0x11` `PUSH_FILE` *(PC → Celular)* / `0x91`
- **Req flags:**
  - `0x01 = verifyXxHash64` (el cliente envía hash trailer de 8B al final de los datos)
  - `0x02 = preserveMtime`
  - `0x04 = useTempPartFile` (escribe en `.fluxcopy.part` y renombra al finalizar)
  - `0x08 = preallocate` (`setLength` antes de escribir)
  - `0x10 = triggerMediaScan`
- **Req payload:** `offset (int64)`, `transferBytes (int64)`, `totalFileSize (int64)`, `mtimeMs (int64)`, `pathLen (uint16)`, `path (UTF-8)`
- **Flujo:**
  1. Si el servidor acepta la escritura, envía `0x91` preliminar con `status = 0xFE (READY_FOR_DATA)` (o error si no hay espacio/permisos).
  2. Cliente transmite exactamente `transferBytes` en crudo + `expectedXxHash64 (int64)` (si flag `0x01` activo).
  3. Servidor responde `0x91` final: `status (uint8)`, `bytesWritten (int64)`, `actualXxHash64 (int64)`.

### `0x12` `PULL_BATCH` *(Celular → PC - Ráfaga de archivos pequeños)* / `0x92`
- **Req payload:** `count (uint32)` seguido de `count` elementos `[pathLen (uint16), path (UTF-8)]`
- **Resp:** Header `0x92` (`status (uint8)`, `count (uint32)`) seguido por un stream continuo de `count` elementos:
  - `itemStatus (uint8)` (`0 = OK`, `4 = NOT_FOUND`, `5 = IO_ERROR`)
  - `pathLen (uint16)` + `path (UTF-8)`
  - Si `itemStatus == 0`: `size (int64)` + `mtimeMs (int64)` + `[size bytes en crudo]` + `xxHash64 (int64)`

### `0x13` `PUSH_BATCH` *(PC → Celular - Ráfaga de archivos pequeños)* / `0x93`
- **Req flags:** `0x01 = verifyXxHash64`, `0x02 = preserveMtime`, `0x04 = triggerMediaScan`
- **Req payload:** `count (uint32)`
- **Flujo:**
  1. Servidor envía `0x93` con `status = 0xFE (READY_FOR_DATA)`.
  2. Cliente transmite `count` elementos secuencialmente:
     - `pathLen (uint16)` + `path (UTF-8)` + `size (int64)` + `mtimeMs (int64)` + `[size bytes en crudo]` + (si `0x01`: `expectedXxHash64 (int64)`).
  3. Servidor responde `0x93` final: `status (uint8)`, `succeededCount (uint32)`, `failedCount (uint32)`, `totalBytesWritten (int64)`.

### `0x20` `CLIPBOARD_GET` / `0x21` `CLIPBOARD_SET`
- `0x20`: Devuelve texto actual del portapapeles del móvil (`status (1B)`, `textLen (uint32)`, `text (UTF-8)`).
- `0x21`: Establece texto en el portapapeles del móvil (`textLen (uint32)`, `text (UTF-8)` → `status (1B)`).

### `0x22` `DEVICE_METRICS`
- Devuelve métricas en tiempo real: `batteryPercent (uint8)`, `isCharging (uint8)`, `batteryTempTenthsC (int16)`, `freeStorageBytes (int64)`, `activeWorkers (uint16)`, `currentRxBytesPerSec (int64)`, `currentTxBytesPerSec (int64)`.

### `0x23` `MEDIA_SCAN`
- **Req payload:** `count (uint16)` + `[pathLen (uint16), path (UTF-8)] * count`
- **Resp payload:** `status (uint8)`

### `0x24` `ENGINE_SHUTDOWN` / `0xA4`
- **Req flags:** `0x01 = force` (por defecto `0x00` detiene solo si `launchOrigin == PC_AUTO` y no hay workers activos)
- **Req payload:** vacío (`0` bytes)
- **Resp payload:** `status (uint8)`, `willShutdown (uint8)`, `launchOrigin (uint8)` (`0 = NONE`, `1 = MANUAL`, `2 = PC_AUTO`)

### `0x25` `ENGINE_STATUS` / `0xA5`
- **Req payload:** vacío (`0` bytes)
- **Resp payload:** `status (uint8)`, `launchOrigin (uint8)`, `port (uint16)`, `activeWorkers (uint16)`

---

## 4. Códigos de Estado (`Status`)
- `0x00`: `OK`
- `0x01`: `ERR_AUTH`
- `0x02`: `ERR_UNSUPPORTED_VERSION`
- `0x03`: `ERR_INVALID_REQUEST`
- `0x04`: `ERR_NOT_FOUND`
- `0x05`: `ERR_IO`
- `0x06`: `ERR_ACCESS_DENIED` (path traversal o falta de permiso `MANAGE_EXTERNAL_STORAGE`)
- `0x07`: `ERR_HASH_MISMATCH`
- `0x08`: `ERR_NO_SPACE`
- `0xFE`: `READY_FOR_DATA`
- `0xFF`: `ERR_UNKNOWN`
