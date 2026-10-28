import Foundation

/// One cue (or cue part) from an Eos cue list.
public struct Cue: Identifiable, Equatable, Sendable {
    public var list: Int
    public var number: String
    public var part: Int
    public var index: Int
    public var uid: String
    public var label: String
    /// Times are in milliseconds; nil when not set on the console.
    public var upTime: Int?
    public var upDelay: Int?
    public var downTime: Int?
    public var downDelay: Int?
    public var followTime: Int?
    public var hangTime: Int?
    public var mark: String
    public var block: String
    public var assert: String
    public var link: String
    public var notes: String
    public var scene: String

    public var id: String { Cue.id(list: list, number: number, part: part) }

    public static func id(list: Int, number: String, part: Int) -> String {
        "\(list)/\(number)/\(part)"
    }

    public init(list: Int, number: String, part: Int = 0, index: Int = 0, uid: String = "", label: String = "",
                upTime: Int? = nil, upDelay: Int? = nil, downTime: Int? = nil, downDelay: Int? = nil,
                followTime: Int? = nil, hangTime: Int? = nil, mark: String = "", block: String = "",
                assert: String = "", link: String = "", notes: String = "", scene: String = "") {
        self.list = list
        self.number = number
        self.part = part
        self.index = index
        self.uid = uid
        self.label = label
        self.upTime = upTime
        self.upDelay = upDelay
        self.downTime = downTime
        self.downDelay = downDelay
        self.followTime = followTime
        self.hangTime = hangTime
        self.mark = mark
        self.block = block
        self.assert = assert
        self.link = link
        self.notes = notes
        self.scene = scene
    }

    /// Display number, e.g. "12.5" or "12.5 P2".
    public var displayNumber: String { part > 0 ? "\(number) P\(part)" : number }

    /// Numeric value for sorting ("12.5" -> 12.5).
    public var sortKey: Double { Double(number) ?? .greatestFiniteMagnitude }
}

/// Live state of a monitored channel.
public struct ChannelState: Identifiable, Equatable, Sendable {
    public var number: Int
    public var intensity: Float?
    public var label: String
    public var reference: String
    public var updatedAt: Date?

    public var id: Int { number }

    public init(number: Int, intensity: Float? = nil, label: String = "", reference: String = "", updatedAt: Date? = nil) {
        self.number = number
        self.intensity = intensity
        self.label = label
        self.reference = reference
        self.updatedAt = updatedAt
    }
}

public enum EosTime {
    /// Formats a millisecond time the way Eos shows it: "3", "2.5", "1:05".
    public static func format(_ ms: Int?) -> String {
        guard let ms, ms >= 0 else { return "" }
        let seconds = Double(ms) / 1000
        if seconds >= 60 {
            let minutes = Int(seconds) / 60
            let rest = seconds - Double(minutes * 60)
            let restString = rest.truncatingRemainder(dividingBy: 1) == 0
                ? String(format: "%02d", Int(rest))
                : String(format: "%04.1f", rest)
            return "\(minutes):\(restString)"
        }
        if seconds.truncatingRemainder(dividingBy: 1) == 0 { return String(Int(seconds)) }
        return String(format: "%g", (seconds * 100).rounded() / 100)
    }
}

public enum ChannelListParser {
    /// Parses "1-10, 21, 50 thru 55" into a sorted, de-duplicated channel list.
    public static func parse(_ text: String) -> [Int] {
        let normalized = text.lowercased()
            .replacingOccurrences(of: "thru", with: "-")
            .replacingOccurrences(of: #"\s*-\s*"#, with: "-", options: .regularExpression)
        var result = Set<Int>()
        for token in normalized.split(whereSeparator: { $0 == "," || $0 == ";" || $0.isWhitespace }) {
            let bounds = token.split(separator: "-")
            if bounds.count == 2, let a = Int(bounds[0]), let b = Int(bounds[1]) {
                let range = min(a, b)...max(a, b)
                guard range.count <= 1000 else { continue }
                result.formUnion(range.filter { $0 > 0 })
            } else if bounds.count == 1, let n = Int(bounds[0]), n > 0 {
                result.insert(n)
            }
        }
        return result.sorted()
    }
}
