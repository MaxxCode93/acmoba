#include "core/crypto/XxHash64.h"
#include "core/protocol/Flx1Protocol.h"
#include "core/transfer/AdaptiveScheduler.h"

#include <cassert>
#include <cstring>
#include <iostream>
#include <vector>

using namespace fluxcopy::crypto;
using namespace fluxcopy::protocol;
using namespace fluxcopy::transfer;

static void testXxHash64Vectors() {
    assert(XxHash64::hash("", 0, 0) == 0xEF46DB3751D8E999ULL);
    assert(XxHash64::hash("abc", 3, 0) == 0x44BC2CF5AD770999ULL);

    uint8_t data[100]{};
    for (int i = 0; i < 100; ++i) {
        data[i] = static_cast<uint8_t>(i);
    }
    const uint64_t expected100 = 0x6AC1E58032166597ULL;
    assert(XxHash64::hash(data, sizeof(data), 0) == expected100);

    XxHash64 streaming;
    streaming.update(data, 7);
    streaming.update(data + 7, 33);
    streaming.update(data + 40, 29);
    streaming.update(data + 69, 31);
    assert(streaming.digest() == expected100);
}

static void testFlx1Framing() {
    BinaryWriter w;
    w.writeU8(0x01)
        .writeU16(39876)
        .writeI32(-42)
        .writeI64(1234567890123LL)
        .writeStringU16("motorola moto g51 5G");

    const auto frame = encodeFrame(static_cast<uint8_t>(Opcode::PullFile), PullComputeXxHash64, 99, w.buffer());
    const FrameHeader hdr = decodeFrameHeader(frame.data());
    assert(hdr.opcode == 0x10);
    assert(hdr.flags == 0x01);
    assert(hdr.requestId == 99);
    assert(hdr.payloadLen == w.buffer().size());

    BinaryReader r(frame.data() + 10, hdr.payloadLen);
    assert(r.readU8() == 0x01);
    assert(r.readU16() == 39876);
    assert(r.readI32() == -42);
    assert(r.readI64() == 1234567890123LL);
    assert(r.readStringU16() == "motorola moto g51 5G");
    assert(r.remaining() == 0);

    const auto hello = buildHelloPacket(Role::Control, AllClientCaps, "PC-Win11", "481200");
    assert(std::memcmp(hello.data(), "FLX1", 4) == 0);
}

static void testAdaptiveScheduler() {
    std::vector<TransferEntry> items;
    for (int i = 0; i < 5; ++i) {
        TransferEntry e;
        e.direction = Direction::PullToPc;
        e.sourcePath = "/sdcard/a_" + std::to_string(i) + ".jpg";
        e.sizeBytes = 500 * 1024;
        items.push_back(e);
    }
    TransferEntry med;
    med.direction = Direction::PullToPc;
    med.sourcePath = "/sdcard/med.zip";
    med.sizeBytes = 10LL * 1024 * 1024;
    items.push_back(med);

    TransferEntry big;
    big.direction = Direction::PullToPc;
    big.sourcePath = "/sdcard/video.mp4";
    big.sizeBytes = 250LL * 1024 * 1024;
    items.push_back(big);

    const auto units = AdaptiveScheduler::buildSchedule(items);
    assert(units.size() == 3);
    assert(units[0].lane == LaneKind::LargeStream);
    assert(units[1].lane == LaneKind::SmallBatch);
    assert(units[1].entries.size() == 5);
    assert(units[2].lane == LaneKind::MediumParallel);
}

int main() {
    testXxHash64Vectors();
    testFlx1Framing();
    testAdaptiveScheduler();
    std::cout << "All FluxCopy C++20 core tests passed!\n";
    return 0;
}
