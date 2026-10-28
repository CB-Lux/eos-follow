import XCTest
@testable import EosKit

final class OSCTests: XCTestCase {
    func testRoundTrip() {
        let msg = OSCMessage("/eos/out/get/cue/1/5/0/list/0/12", [.int(4), .string("uid"), .float(2.5), .bool(true)])
        XCTAssertEqual(OSCMessage.decodePacket(msg.encoded()), [msg])
    }

    func testPaddingIsFourByteAligned() {
        XCTAssertEqual(OSCMessage("/eos").encoded().count % 4, 0)
        XCTAssertEqual(OSCMessage("/eos/ping", [.string("abc")]).encoded().count % 4, 0)
    }

    func testBundleIsFlattened() {
        let a = OSCMessage("/a", [.int(1)]).encoded()
        let b = OSCMessage("/b", [.string("x")]).encoded()
        var bundle = Data()
        bundle.appendOSCString("#bundle")
        bundle.append(contentsOf: [0, 0, 0, 0, 0, 0, 0, 1])
        for element in [a, b] {
            bundle.appendBigEndian(UInt32(element.count))
            bundle.append(element)
        }
        XCTAssertEqual(OSCMessage.decodePacket(bundle).map(\.address), ["/a", "/b"])
    }
}

final class SLIPTests: XCTestCase {
    func testEscapingRoundTrip() {
        let payload = Data([0x01, 0xC0, 0x02, 0xDB, 0x03])
        var decoder = SLIP.Decoder()
        XCTAssertEqual(decoder.feed(SLIP.encode(payload)), [payload])
    }

    func testSplitAndJoinedFrames() {
        let p1 = OSCMessage("/eos/out/ping").encoded()
        let p2 = OSCMessage("/eos/out/active/cue/text", [.string("1/2 Hello 3 50%")]).encoded()
        let stream = SLIP.encode(p1) + SLIP.encode(p2)
        var decoder = SLIP.Decoder()
        let cut = stream.count / 2 + 1
        let first = decoder.feed(stream.prefix(cut))
        let second = decoder.feed(stream.suffix(from: cut))
        XCTAssertEqual(first + second, [p1, p2])
    }
}

final class ParserTests: XCTestCase {
    func testCueCount() {
        XCTAssertEqual(EosParser.parse(OSCMessage("/eos/out/get/cue/1/count", [.int(42)])), .cueCount(list: 1, count: 42))
    }

    func testCueListReply() {
        var args: [OSCArgument] = [.int(3), .string("UID-1"), .string("Sunrise"),
                                   .int(5000), .int(1000), .int(3000), .int(-1)]
        args += Array(repeating: .int(-1), count: 9)            // 7...15
        args += [.string("M"), .string(""), .string(""), .string("")] // 16...19
        args += [.int(2000), .int(-1)]                          // 20, 21
        args += Array(repeating: .int(0), count: 5)             // 22...26
        args += [.string("Check door"), .string("Act 1")]       // 27, 28
        guard case .cue(let cue)? = EosParser.parse(OSCMessage("/eos/out/get/cue/1/12.5/0/list/3/40", args)) else {
            return XCTFail("expected cue")
        }
        XCTAssertEqual(cue.number, "12.5")
        XCTAssertEqual(cue.label, "Sunrise")
        XCTAssertEqual(cue.upTime, 5000)
        XCTAssertEqual(cue.upDelay, 1000)
        XCTAssertEqual(cue.downTime, 3000)
        XCTAssertNil(cue.downDelay)
        XCTAssertEqual(cue.followTime, 2000)
        XCTAssertNil(cue.hangTime)
        XCTAssertEqual(cue.mark, "M")
        XCTAssertEqual(cue.notes, "Check door")
        XCTAssertEqual(cue.scene, "Act 1")
    }

    func testIgnoresCueSubReplies() {
        XCTAssertNil(EosParser.parse(OSCMessage("/eos/out/get/cue/1/5/0/fx/0/0", [.int(0)])))
    }

    func testActiveAndPending() {
        XCTAssertEqual(EosParser.parse(OSCMessage("/eos/out/active/cue/1/7", [.float(0.5)])),
                       .activeCue(list: 1, number: "7", progress: 0.5))
        XCTAssertEqual(EosParser.parse(OSCMessage("/eos/out/pending/cue/1/8")), .pendingCue(list: 1, number: "8"))
        XCTAssertEqual(EosParser.parse(OSCMessage("/eos/out/active/cue/text", [.string("1/7 Night 5 100%")])),
                       .activeCueText("1/7 Night 5 100%"))
        XCTAssertEqual(EosParser.parse(OSCMessage("/eos/out/notify/cue/2", [.int(1), .string("5")])),
                       .cueListChanged(list: 2))
    }

    func testWheel() {
        XCTAssertEqual(EosParser.parse(OSCMessage("/eos/out/active/wheel/1", [.string("Intens  [50]"), .int(1), .float(50)])),
                       .wheel(index: 1, name: "Intens  [50]", category: 1, value: 50))
    }

    func testChannelText() {
        let text = "12 [50] Front Wash @ Pr 3"
        XCTAssertEqual(EosChannelText.channelNumber(text), 12)
        XCTAssertEqual(EosChannelText.intensity(text), 50)
        XCTAssertEqual(EosChannelText.reference(text), "Pr 3")
        XCTAssertEqual(EosChannelText.label(text), "Front Wash")
        XCTAssertEqual(EosChannelText.intensity("3 [FL]"), 100)
    }
}

final class HelperTests: XCTestCase {
    func testChannelListParser() {
        XCTAssertEqual(ChannelListParser.parse("1-3, 7; 10 thru 12 5 - 4"), [1, 2, 3, 4, 5, 7, 10, 11, 12])
        XCTAssertEqual(ChannelListParser.parse(""), [])
    }

    func testTimeFormat() {
        XCTAssertEqual(EosTime.format(3000), "3")
        XCTAssertEqual(EosTime.format(2500), "2.5")
        XCTAssertEqual(EosTime.format(65000), "1:05")
        XCTAssertEqual(EosTime.format(nil), "")
    }
}
