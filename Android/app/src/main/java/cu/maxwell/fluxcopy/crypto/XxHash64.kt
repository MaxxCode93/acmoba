package cu.maxwell.fluxcopy.crypto

import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * Implementación pura en Kotlin de XXH64 (xxHash 64-bit) optimizada para ART/ARM64.
 * Soporta hashing en streaming sobre DirectByteBuffer sin asignaciones en el hot-path.
 */
object XxHash64 {
    private const val PRIME64_1: Long = -7046029288634856825L // 0x9E3779B185EBCA87
    private const val PRIME64_2: Long = -4417276706812531889L // 0xC2B2AE3D27D4EB4F
    private const val PRIME64_3: Long = 1609587929392839161L  // 0x165667B19E3779F9
    private const val PRIME64_4: Long = -8796714831421723037L // 0x85EBCA77C2B2AE63
    private const val PRIME64_5: Long = 2870177450012600261L  // 0x27D4EB2F165667C5

    fun hash(data: ByteArray, offset: Int = 0, length: Int = data.size - offset, seed: Long = 0L): Long {
        val streaming = Streaming(seed)
        streaming.update(data, offset, length)
        return streaming.digest()
    }

    fun hash(buffer: ByteBuffer, seed: Long = 0L): Long {
        val dup = buffer.duplicate()
        val streaming = Streaming(seed)
        streaming.update(dup)
        return streaming.digest()
    }

    class Streaming(private val seed: Long = 0L) {
        private var v1: Long = seed + PRIME64_1 + PRIME64_2
        private var v2: Long = seed + PRIME64_2
        private var v3: Long = seed
        private var v4: Long = seed - PRIME64_1
        private var totalLen: Long = 0L
        private val mem = ByteArray(32)
        private val memBuf: ByteBuffer = ByteBuffer.wrap(mem).order(ByteOrder.LITTLE_ENDIAN)
        private var memSize: Int = 0

        fun reset() {
            v1 = seed + PRIME64_1 + PRIME64_2
            v2 = seed + PRIME64_2
            v3 = seed
            v4 = seed - PRIME64_1
            totalLen = 0L
            memSize = 0
        }

        fun update(input: ByteArray, offset: Int = 0, length: Int = input.size - offset) {
            if (length <= 0) return
            totalLen += length
            var pos = offset
            val end = offset + length

            if (memSize + length < 32) {
                System.arraycopy(input, pos, mem, memSize, length)
                memSize += length
                return
            }

            if (memSize > 0) {
                val fill = 32 - memSize
                System.arraycopy(input, pos, mem, memSize, fill)
                v1 = round(v1, memBuf.getLong(0))
                v2 = round(v2, memBuf.getLong(8))
                v3 = round(v3, memBuf.getLong(16))
                v4 = round(v4, memBuf.getLong(24))
                pos += fill
                memSize = 0
            }

            val limit = end - 32
            while (pos <= limit) {
                v1 = round(v1, getLongLE(input, pos))
                v2 = round(v2, getLongLE(input, pos + 8))
                v3 = round(v3, getLongLE(input, pos + 16))
                v4 = round(v4, getLongLE(input, pos + 24))
                pos += 32
            }

            if (pos < end) {
                val rem = end - pos
                System.arraycopy(input, pos, mem, 0, rem)
                memSize = rem
            }
        }

        fun update(buffer: ByteBuffer) {
            val remaining = buffer.remaining()
            if (remaining <= 0) return
            totalLen += remaining

            val prevOrder = buffer.order()
            buffer.order(ByteOrder.LITTLE_ENDIAN)
            try {
                if (memSize + remaining < 32) {
                    buffer.get(mem, memSize, remaining)
                    memSize += remaining
                    return
                }

                if (memSize > 0) {
                    val fill = 32 - memSize
                    buffer.get(mem, memSize, fill)
                    v1 = round(v1, memBuf.getLong(0))
                    v2 = round(v2, memBuf.getLong(8))
                    v3 = round(v3, memBuf.getLong(16))
                    v4 = round(v4, memBuf.getLong(24))
                    memSize = 0
                }

                while (buffer.remaining() >= 32) {
                    v1 = round(v1, buffer.getLong())
                    v2 = round(v2, buffer.getLong())
                    v3 = round(v3, buffer.getLong())
                    v4 = round(v4, buffer.getLong())
                }

                val rem = buffer.remaining()
                if (rem > 0) {
                    buffer.get(mem, 0, rem)
                    memSize = rem
                }
            } finally {
                buffer.order(prevOrder)
            }
        }

        fun digest(): Long {
            var h: Long = if (totalLen >= 32L) {
                var acc = java.lang.Long.rotateLeft(v1, 1) +
                    java.lang.Long.rotateLeft(v2, 7) +
                    java.lang.Long.rotateLeft(v3, 12) +
                    java.lang.Long.rotateLeft(v4, 18)
                acc = mergeRound(acc, v1)
                acc = mergeRound(acc, v2)
                acc = mergeRound(acc, v3)
                acc = mergeRound(acc, v4)
                acc
            } else {
                seed + PRIME64_5
            }

            h += totalLen

            var pos = 0
            while (pos + 8 <= memSize) {
                val k1 = round(0L, memBuf.getLong(pos))
                h = h xor k1
                h = java.lang.Long.rotateLeft(h, 27) * PRIME64_1 + PRIME64_4
                pos += 8
            }

            while (pos + 4 <= memSize) {
                val k1 = (memBuf.getInt(pos).toLong() and 0xFFFFFFFFL) * PRIME64_1
                h = h xor k1
                h = java.lang.Long.rotateLeft(h, 23) * PRIME64_2 + PRIME64_3
                pos += 4
            }

            while (pos < memSize) {
                val k1 = (mem[pos].toLong() and 0xFFL) * PRIME64_5
                h = h xor k1
                h = java.lang.Long.rotateLeft(h, 11) * PRIME64_1
                pos++
            }

            h = h xor (h ushr 33)
            h *= PRIME64_2
            h = h xor (h ushr 29)
            h *= PRIME64_3
            h = h xor (h ushr 32)
            return h
        }
    }

    private fun round(acc: Long, input: Long): Long {
        var a = acc + input * PRIME64_2
        a = java.lang.Long.rotateLeft(a, 31)
        return a * PRIME64_1
    }

    private fun mergeRound(acc: Long, valIn: Long): Long {
        val v = round(0L, valIn)
        var a = acc xor v
        a = a * PRIME64_1 + PRIME64_4
        return a
    }

    private fun getLongLE(b: ByteArray, i: Int): Long {
        return (b[i].toLong() and 0xFFL) or
            ((b[i + 1].toLong() and 0xFFL) shl 8) or
            ((b[i + 2].toLong() and 0xFFL) shl 16) or
            ((b[i + 3].toLong() and 0xFFL) shl 24) or
            ((b[i + 4].toLong() and 0xFFL) shl 32) or
            ((b[i + 5].toLong() and 0xFFL) shl 40) or
            ((b[i + 6].toLong() and 0xFFL) shl 48) or
            ((b[i + 7].toLong() and 0xFFL) shl 56)
    }
}
