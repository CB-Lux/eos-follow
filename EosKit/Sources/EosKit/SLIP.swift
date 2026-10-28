import Foundation

/// SLIP framing (RFC 1055) as used by OSC 1.1 over TCP (Eos port 3037).
public enum SLIP {
    static let end: UInt8 = 0xC0
    static let esc: UInt8 = 0xDB
    static let escEnd: UInt8 = 0xDC
    static let escEsc: UInt8 = 0xDD

    /// Wraps a packet in a double-END SLIP frame.
    public static func encode(_ packet: Data) -> Data {
        var out = Data([end])
        out.reserveCapacity(packet.count + 2)
        for byte in packet {
            switch byte {
            case end: out.append(contentsOf: [esc, escEnd])
            case esc: out.append(contentsOf: [esc, escEsc])
            default: out.append(byte)
            }
        }
        out.append(end)
        return out
    }

    /// Streaming decoder: feed raw TCP bytes, get complete packets back.
    public struct Decoder {
        private var buffer = Data()
        private var escaping = false

        public init() {}

        public mutating func feed(_ data: Data) -> [Data] {
            var packets: [Data] = []
            for byte in data {
                if escaping {
                    escaping = false
                    switch byte {
                    case escEnd: buffer.append(end)
                    case escEsc: buffer.append(esc)
                    default: buffer.append(byte)
                    }
                    continue
                }
                switch byte {
                case end:
                    if !buffer.isEmpty { packets.append(buffer) }
                    buffer.removeAll(keepingCapacity: true)
                case esc:
                    escaping = true
                default:
                    buffer.append(byte)
                }
            }
            return packets
        }
    }
}
