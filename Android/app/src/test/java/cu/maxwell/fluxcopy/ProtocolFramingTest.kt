package cu.maxwell.fluxcopy

import cu.maxwell.fluxcopy.protocol.BinaryReader
import cu.maxwell.fluxcopy.protocol.BinaryWriter
import org.junit.Assert.assertEquals
import org.junit.Test

class ProtocolFramingTest {

    @Test
    fun binaryWriterAndReaderRoundTrip() {
        val bytes = BinaryWriter(64)
            .writeU8(0xFE)
            .writeU16(65000)
            .writeI32(1048576)
            .writeI64(98765432101234L)
            .writeStringU16("DCIM/Camera/VID_001.mp4")
            .writeStringU32("Hola FluxCopy")
            .toByteArray()

        val reader = BinaryReader(bytes)
        assertEquals(0xFE, reader.readU8())
        assertEquals(65000, reader.readU16())
        assertEquals(1048576, reader.readI32())
        assertEquals(98765432101234L, reader.readI64())
        assertEquals("DCIM/Camera/VID_001.mp4", reader.readStringU16())
        assertEquals("Hola FluxCopy", reader.readStringU32())
        assertEquals(0, reader.remaining)
    }
}
