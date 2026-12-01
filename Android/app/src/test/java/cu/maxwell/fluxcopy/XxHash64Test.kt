package cu.maxwell.fluxcopy

import cu.maxwell.fluxcopy.crypto.XxHash64
import org.junit.Assert.assertEquals
import org.junit.Test
import java.nio.ByteBuffer

class XxHash64Test {

    @Test
    fun emptyInputMatchesOfficialVector() {
        val hash = XxHash64.hash(ByteArray(0), seed = 0L)
        assertEquals(0xEF46DB3751D8E999UL.toLong(), hash)
    }

    @Test
    fun abcInputMatchesOfficialVector() {
        val hash = XxHash64.hash("abc".toByteArray(Charsets.UTF_8), seed = 0L)
        assertEquals(0x44BC2CF5AD770999UL.toLong(), hash)
    }

    @Test
    fun hundredBytesMatchesOfficialVectorAndDirectBufferStreaming() {
        val data = ByteArray(100) { it.toByte() }
        val expected = 0x6AC1E58032166597UL.toLong()

        assertEquals(expected, XxHash64.hash(data, seed = 0L))

        val direct = ByteBuffer.allocateDirect(100)
        direct.put(data)
        direct.flip()
        assertEquals(expected, XxHash64.hash(direct, seed = 0L))

        val streaming = XxHash64.Streaming(0L)
        streaming.update(data, 0, 7)
        streaming.update(data, 7, 19)
        streaming.update(data, 26, 33)
        streaming.update(data, 59, 41)
        assertEquals(expected, streaming.digest())
    }
}
