package cu.maxwell.fluxcopy.storage

import android.Manifest
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.media.MediaScannerConnection
import android.os.BatteryManager
import android.os.Build
import android.os.Environment
import android.os.StatFs
import android.os.storage.StorageManager
import androidx.core.content.ContextCompat
import cu.maxwell.fluxcopy.crypto.XxHash64
import cu.maxwell.fluxcopy.model.DeviceMetricsSnapshot
import cu.maxwell.fluxcopy.model.StorageBenchmarkResult
import cu.maxwell.fluxcopy.model.StorageRootInfo
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.io.File
import java.io.RandomAccessFile
import java.nio.ByteBuffer
import java.util.concurrent.ConcurrentLinkedQueue
import java.util.concurrent.atomic.AtomicBoolean

class StorageInspector(private val context: Context) {

    private val appContext = context.applicationContext
    private val pendingMediaScanPaths = ConcurrentLinkedQueue<String>()
    private val isScanningMedia = AtomicBoolean(false)

    fun hasFullStorageAccess(): Boolean {
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            Environment.isExternalStorageManager()
        } else {
            val readOk = ContextCompat.checkSelfPermission(
                appContext,
                Manifest.permission.READ_EXTERNAL_STORAGE
            ) == PackageManager.PERMISSION_GRANTED
            val writeOk = if (Build.VERSION.SDK_INT <= Build.VERSION_CODES.Q) {
                ContextCompat.checkSelfPermission(
                    appContext,
                    Manifest.permission.WRITE_EXTERNAL_STORAGE
                ) == PackageManager.PERMISSION_GRANTED
            } else {
                true
            }
            readOk && writeOk
        }
    }

    fun getPrimaryRootFile(): File {
        return Environment.getExternalStorageDirectory()
    }

    fun listStorageRoots(): List<StorageRootInfo> {
        val roots = mutableListOf<StorageRootInfo>()
        val seenPaths = HashSet<String>()

        val primary = getPrimaryRootFile()
        addRootIfValid(
            roots = roots,
            seenPaths = seenPaths,
            id = "internal",
            label = "Almacenamiento Interno",
            dir = primary,
            isRemovable = false
        )

        val storageManager = appContext.getSystemService(Context.STORAGE_SERVICE) as? StorageManager
        if (storageManager != null) {
            val volumes = storageManager.storageVolumes
            volumes.forEachIndexed { index, volume ->
                val dir: File? = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                    volume.directory
                } else {
                    try {
                        val method = volume.javaClass.getMethod("getPathFile")
                        method.invoke(volume) as? File
                    } catch (_: Throwable) {
                        null
                    }
                }
                if (dir != null && dir.exists()) {
                    val desc = volume.getDescription(appContext) ?: "Volumen ${index + 1}"
                    addRootIfValid(
                        roots = roots,
                        seenPaths = seenPaths,
                        id = if (volume.isPrimary) "internal" else "vol_$index",
                        label = desc,
                        dir = dir,
                        isRemovable = volume.isRemovable
                    )
                }
            }
        }

        val quickDirs = listOf(
            "dcim" to ("Cámara (DCIM)" to Environment.DIRECTORY_DCIM),
            "pictures" to ("Imágenes" to Environment.DIRECTORY_PICTURES),
            "downloads" to ("Descargas" to Environment.DIRECTORY_DOWNLOADS),
            "documents" to ("Documentos" to Environment.DIRECTORY_DOCUMENTS),
            "movies" to ("Videos" to Environment.DIRECTORY_MOVIES),
            "music" to ("Música" to Environment.DIRECTORY_MUSIC)
        )
        for ((id, pair) in quickDirs) {
            val (label, envDir) = pair
            val f = File(primary, envDir)
            if (f.exists() && f.isDirectory) {
                val canonical = safeCanonical(f)
                if (seenPaths.add(canonical)) {
                    val stat = safeStatFs(f)
                    roots.add(
                        StorageRootInfo(
                            id = "quick_$id",
                            label = label,
                            path = canonical,
                            totalBytes = stat.first,
                            freeBytes = stat.second,
                            isRemovable = false
                        )
                    )
                }
            }
        }

        return roots
    }

    private fun addRootIfValid(
        roots: MutableList<StorageRootInfo>,
        seenPaths: MutableSet<String>,
        id: String,
        label: String,
        dir: File,
        isRemovable: Boolean
    ) {
        if (!dir.exists() || !dir.isDirectory) return
        val canonical = safeCanonical(dir)
        if (!seenPaths.add(canonical)) return
        val (total, free) = safeStatFs(dir)
        roots.add(
            StorageRootInfo(
                id = id,
                label = label,
                path = canonical,
                totalBytes = total,
                freeBytes = free,
                isRemovable = isRemovable
            )
        )
    }

    fun resolveSafePath(requestedPath: String): File? {
        val trimmed = requestedPath.trim()
        if (trimmed.isEmpty()) return null

        val rawFile = if (trimmed.startsWith("/")) {
            File(trimmed)
        } else {
            File(getPrimaryRootFile(), trimmed)
        }

        val canonicalTarget = safeCanonical(rawFile)
        val allowedBases = getAllowedBaseCanonicalPaths()
        val isAllowed = allowedBases.any { base ->
            canonicalTarget == base || canonicalTarget.startsWith("$base${File.separator}")
        }
        return if (isAllowed) File(canonicalTarget) else null
    }

    fun getAllowedBaseCanonicalPaths(): List<String> {
        val bases = mutableSetOf<String>()
        bases.add(safeCanonical(getPrimaryRootFile()))
        val storageManager = appContext.getSystemService(Context.STORAGE_SERVICE) as? StorageManager
        storageManager?.storageVolumes?.forEach { vol ->
            val dir = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                vol.directory
            } else {
                try {
                    vol.javaClass.getMethod("getPathFile").invoke(vol) as? File
                } catch (_: Throwable) {
                    null
                }
            }
            if (dir != null && dir.exists()) {
                bases.add(safeCanonical(dir))
            }
        }
        return bases.toList()
    }

    fun getDeviceMetrics(): DeviceMetricsSnapshot {
        val intent = appContext.registerReceiver(null, IntentFilter(Intent.ACTION_BATTERY_CHANGED))
        val level = intent?.getIntExtra(BatteryManager.EXTRA_LEVEL, -1) ?: -1
        val scale = intent?.getIntExtra(BatteryManager.EXTRA_SCALE, 100) ?: 100
        val percent = if (level >= 0 && scale > 0) (level * 100) / scale else 0
        val status = intent?.getIntExtra(BatteryManager.EXTRA_STATUS, -1) ?: -1
        val isCharging = status == BatteryManager.BATTERY_STATUS_CHARGING ||
            status == BatteryManager.BATTERY_STATUS_FULL
        val tempTenths = intent?.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, 0) ?: 0
        val (total, free) = safeStatFs(getPrimaryRootFile())
        return DeviceMetricsSnapshot(
            batteryPercent = percent.coerceIn(0, 100),
            isCharging = isCharging,
            batteryTempTenthsC = tempTenths,
            freeStorageBytes = free,
            totalStorageBytes = total
        )
    }

    fun enqueueMediaScan(path: String) {
        pendingMediaScanPaths.offer(path)
        flushMediaScanQueue()
    }

    fun enqueueMediaScanBatch(paths: List<String>) {
        if (paths.isEmpty()) return
        pendingMediaScanPaths.addAll(paths)
        flushMediaScanQueue()
    }

    private fun flushMediaScanQueue() {
        if (!isScanningMedia.compareAndSet(false, true)) return
        val batch = mutableListOf<String>()
        while (batch.size < 128) {
            val item = pendingMediaScanPaths.poll() ?: break
            batch.add(item)
        }
        if (batch.isEmpty()) {
            isScanningMedia.set(false)
            return
        }
        MediaScannerConnection.scanFile(
            appContext,
            batch.toTypedArray(),
            null
        ) { _, _ ->
            isScanningMedia.set(false)
            if (pendingMediaScanPaths.isNotEmpty()) {
                flushMediaScanQueue()
            }
        }
    }

    suspend fun runStorageBenchmark(
        testSizeMB: Int = 64,
        bufferBytes: Int = 1024 * 1024
    ): StorageBenchmarkResult = withContext(Dispatchers.IO) {
        val tempFile = File(appContext.cacheDir, "fluxcopy_bench_${System.currentTimeMillis()}.tmp")
        val totalBytes = testSizeMB.toLong() * 1024L * 1024L
        val buffer = ByteBuffer.allocateDirect(bufferBytes)
        for (i in 0 until bufferBytes) {
            buffer.put((i * 31 + 7).toByte())
        }
        buffer.flip()

        var writeMBps = 0.0
        var readMBps = 0.0
        var hashMBps = 0.0

        try {
            val writeStart = System.nanoTime()
            RandomAccessFile(tempFile, "rw").use { raf ->
                raf.setLength(totalBytes)
                val ch = raf.channel
                var written = 0L
                while (written < totalBytes) {
                    buffer.rewind()
                    val remaining = totalBytes - written
                    if (remaining < bufferBytes) {
                        buffer.limit(remaining.toInt())
                    }
                    while (buffer.hasRemaining()) {
                        written += ch.write(buffer)
                    }
                }
                ch.force(false)
            }
            val writeNs = (System.nanoTime() - writeStart).coerceAtLeast(1L)
            writeMBps = (totalBytes.toDouble() / (1024.0 * 1024.0)) / (writeNs / 1_000_000_000.0)

            val hasher = XxHash64.Streaming()
            val readBuffer = ByteBuffer.allocateDirect(bufferBytes)
            val readStart = System.nanoTime()
            RandomAccessFile(tempFile, "r").use { raf ->
                val ch = raf.channel
                while (true) {
                    readBuffer.clear()
                    val n = ch.read(readBuffer)
                    if (n <= 0) break
                }
            }
            val readNs = (System.nanoTime() - readStart).coerceAtLeast(1L)
            readMBps = (totalBytes.toDouble() / (1024.0 * 1024.0)) / (readNs / 1_000_000_000.0)

            val hashStart = System.nanoTime()
            RandomAccessFile(tempFile, "r").use { raf ->
                val ch = raf.channel
                while (true) {
                    readBuffer.clear()
                    val n = ch.read(readBuffer)
                    if (n <= 0) break
                    readBuffer.flip()
                    hasher.update(readBuffer)
                }
            }
            hasher.digest()
            val hashNs = (System.nanoTime() - hashStart).coerceAtLeast(1L)
            hashMBps = (totalBytes.toDouble() / (1024.0 * 1024.0)) / (hashNs / 1_000_000_000.0)
        } finally {
            tempFile.delete()
        }

        StorageBenchmarkResult(
            writeSpeedMBps = writeMBps,
            readSpeedMBps = readMBps,
            hashSpeedMBps = hashMBps,
            testSizeMB = testSizeMB,
            bufferSizeKB = bufferBytes / 1024
        )
    }

    fun safeStatFs(dir: File): Pair<Long, Long> {
        return try {
            val stat = StatFs(dir.absolutePath)
            stat.totalBytes to stat.availableBytes
        } catch (_: Throwable) {
            0L to 0L
        }
    }

    private fun safeCanonical(file: File): String {
        return try {
            file.canonicalPath
        } catch (_: Throwable) {
            file.absolutePath
        }
    }
}
