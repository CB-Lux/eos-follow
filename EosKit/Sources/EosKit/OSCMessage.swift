import Foundation

/// A single OSC argument.
public enum OSCArgument: Equatable, Sendable {
    case int(Int32)
    case float(Float)
    case string(String)
    case blob(Data)
    case bool(Bool)
    case null

    public var intValue: Int? {
        switch self {
        case .int(let v): return Int(v)
        case .float(let v): return Int(v)
        case .string(let s): return Int(s)
        case .bool(let b): return b ? 1 : 0
        default: return nil
        }
    }

    public var floatValue: Float? {
        switch self {
        case .int(let v): return Float(v)
        case .float(let v): return v
        case .string(let s): return Float(s)
        default: return nil
        }
    }

    public var stringValue: String? {
        switch self {
        case .string(let s): return s
        case .int(let v): return String(v)
        case .float(let v): return String(v)
        default: return nil
        }
    }
}

/// An OSC 1.0/1.1 message.
public struct OSCMessage: Equatable, Sendable {
    public var address: String
    public var arguments: [OSCArgument]

    public init(_ address: String, _ arguments: [OSCArgument] = []) {
        self.address = address
        self.arguments = arguments
    }

    /// Address split into its path components, e.g. "/eos/out/ping" -> ["eos", "out", "ping"].
    public var addressParts: [String] {
        address.split(separator: "/", omittingEmptySubsequences: true).map(String.init)
    }

    // MARK: Encoding

    public func encoded() -> Data {
        var data = Data()
        data.appendOSCString(address)
        var tags = ","
        for arg in arguments {
            switch arg {
            case .int: tags += "i"
            case .float: tags += "f"
            case .string: tags += "s"
            case .blob: tags += "b"
            case .bool(let b): tags += b ? "T" : "F"
            case .null: tags += "N"
            }
        }
        data.appendOSCString(tags)
        for arg in arguments {
            switch arg {
            case .int(let v): data.appendBigEndian(UInt32(bitPattern: v))
            case .float(let v): data.appendBigEndian(v.bitPattern)
            case .string(let s): data.appendOSCString(s)
            case .blob(let b):
                data.appendBigEndian(UInt32(b.count))
                data.append(b)
                data.appendPadding(for: b.count)
            case .bool, .null: break
            }
        }
        return data
    }

    // MARK: Decoding

    /// Decodes an OSC packet. Bundles are flattened into their contained messages.
    public static func decodePacket(_ data: Data) -> [OSCMessage] {
        var reader = OSCReader(data: Data(data))
        if data.starts(with: Array("#bundle".utf8)) {
            guard (try? reader.readString()) != nil, (try? reader.readUInt64()) != nil else { return [] }
            var messages: [OSCMessage] = []
            while !reader.isAtEnd {
                guard let size = try? reader.readUInt32(), let element = try? reader.readBytes(Int(size)) else { break }
                messages += decodePacket(element)
            }
            return messages
        }
        if let message = try? decodeMessage(&reader) { return [message] }
        return []
    }

    static func decodeMessage(_ reader: inout OSCReader) throws -> OSCMessage {
        let address = try reader.readString()
        guard address.hasPrefix("/") else { throw OSCError.malformed }
        if reader.isAtEnd { return OSCMessage(address) }
        let tags = try reader.readString()
        guard tags.hasPrefix(",") else { throw OSCError.malformed }
        var args: [OSCArgument] = []
        for tag in tags.dropFirst() {
            switch tag {
            case "i": args.append(.int(Int32(bitPattern: try reader.readUInt32())))
            case "f": args.append(.float(Float(bitPattern: try reader.readUInt32())))
            case "s", "S": args.append(.string(try reader.readString()))
            case "b":
                let size = Int(try reader.readUInt32())
                args.append(.blob(try reader.readBytes(size)))
                try reader.skipPadding(for: size)
            case "h": args.append(.int(Int32(truncatingIfNeeded: Int64(bitPattern: try reader.readUInt64()))))
            case "d": args.append(.float(Float(Double(bitPattern: try reader.readUInt64()))))
            case "T": args.append(.bool(true))
            case "F": args.append(.bool(false))
            case "N", "I": args.append(.null)
            default: throw OSCError.unsupportedType(tag)
            }
        }
        return OSCMessage(address, args)
    }
}

public enum OSCError: Error {
    case malformed
    case unsupportedType(Character)
}

struct OSCReader {
    let data: Data
    var offset = 0

    init(data: Data) { self.data = data }

    var isAtEnd: Bool { offset >= data.count }

    mutating func readBytes(_ count: Int) throws -> Data {
        guard count >= 0, offset + count <= data.count else { throw OSCError.malformed }
        let start = data.startIndex + offset
        offset += count
        return data.subdata(in: start..<(start + count))
    }

    mutating func readUInt32() throws -> UInt32 {
        let bytes = try readBytes(4)
        return bytes.reduce(0) { ($0 << 8) | UInt32($1) }
    }

    mutating func readUInt64() throws -> UInt64 {
        let bytes = try readBytes(8)
        return bytes.reduce(0) { ($0 << 8) | UInt64($1) }
    }

    mutating func readString() throws -> String {
        let start = data.startIndex + offset
        guard let end = data[start...].firstIndex(of: 0) else { throw OSCError.malformed }
        let string = String(decoding: data[start..<end], as: UTF8.self)
        let length = end - start + 1
        offset += (length + 3) & ~3
        guard offset <= data.count else { throw OSCError.malformed }
        return string
    }

    mutating func skipPadding(for count: Int) throws {
        let pad = (4 - count % 4) % 4
        _ = try readBytes(pad)
    }
}

extension Data {
    mutating func appendOSCString(_ string: String) {
        let bytes = Array(string.utf8)
        append(contentsOf: bytes)
        append(0)
        appendPadding(for: bytes.count + 1)
    }

    mutating func appendPadding(for count: Int) {
        let pad = (4 - count % 4) % 4
        append(contentsOf: [UInt8](repeating: 0, count: pad))
    }

    mutating func appendBigEndian(_ value: UInt32) {
        append(contentsOf: [UInt8(value >> 24 & 0xFF), UInt8(value >> 16 & 0xFF), UInt8(value >> 8 & 0xFF), UInt8(value & 0xFF)])
    }
}
