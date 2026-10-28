import Foundation

/// High-level events decoded from Eos `/eos/out/...` OSC messages.
public enum EosEvent: Equatable, Sendable {
    case ping
    case showName(String)
    case cueCount(list: Int, count: Int)
    case cue(Cue)
    /// Cue data in a list changed on the console; re-fetch it.
    case cueListChanged(list: Int)
    /// Active cue with fade progress 0...1. `list == nil` means no active cue.
    case activeCue(list: Int?, number: String?, progress: Float)
    case activeCueText(String)
    case pendingCue(list: Int?, number: String?)
    case pendingCueText(String)
    /// `/eos/out/active/chan` text for the currently selected channel(s) of our OSC user.
    case activeChannel(text: String)
    /// Encoder wheel output for the current selection: name like "Intens [50]", category, value.
    case wheel(index: Int, name: String, category: Int, value: Float)
}

public enum EosParser {
    public static func parse(_ message: OSCMessage) -> EosEvent? {
        let p = message.addressParts
        let args = message.arguments
        guard p.count >= 3, p[0] == "eos", p[1] == "out" else { return nil }
        let rest = Array(p.dropFirst(2))

        switch rest.first {
        case "ping":
            return .ping

        case "show":
            if rest.count == 2, rest[1] == "name", let name = args.first?.stringValue { return .showName(name) }

        case "get":
            return parseGet(Array(rest.dropFirst()), args)

        case "notify":
            // /eos/out/notify/cue/<list>
            if rest.count >= 3, rest[1] == "cue", let list = Int(rest[2]) { return .cueListChanged(list: list) }

        case "active":
            return parseActivePending(Array(rest.dropFirst()), args, active: true)

        case "pending":
            return parseActivePending(Array(rest.dropFirst()), args, active: false)

        default:
            break
        }
        return nil
    }

    // /eos/out/get/cue/<list>/count = <n>
    // /eos/out/get/cue/<list>/<cue>/<part>/list/<index>/<count> = <args...>
    private static func parseGet(_ p: [String], _ args: [OSCArgument]) -> EosEvent? {
        guard p.count >= 3, p[0] == "cue", let list = Int(p[1]) else { return nil }
        if p.count == 3, p[2] == "count" {
            return args.first?.intValue.map { .cueCount(list: list, count: $0) }
        }
        guard p.count >= 5, p[4] == "list" else { return nil } // ignore fx/links/actions sub-replies
        let number = p[2]
        let part = Int(p[3]) ?? 0
        return .cue(cue(list: list, number: number, part: part, args: args))
    }

    /// Builds a cue from the Eos "list" reply. Argument order (Eos Show Control Guide, cue get):
    /// 0 index, 1 uid, 2 label, 3 up time, 4 up delay, 5 down time, 6 down delay,
    /// 7 focus time, 8 focus delay, 9 color time, 10 color delay, 11 beam time, 12 beam delay,
    /// 13 preheat, 14 curve, 15 rate, 16 mark, 17 block, 18 assert, 19 link, 20 follow time,
    /// 21 hang time, 22 all fade, 23 loop, 24 solo, 25 timecode, 26 part count, 27 notes,
    /// 28 scene, 29 scene end, 30 cue part index.
    static func cue(list: Int, number: String, part: Int, args: [OSCArgument]) -> Cue {
        func s(_ i: Int) -> String { i < args.count ? (args[i].stringValue ?? "") : "" }
        func t(_ i: Int) -> Int? {
            guard i < args.count, let v = args[i].intValue, v >= 0 else { return nil }
            return v
        }
        return Cue(
            list: list, number: number, part: part,
            index: t(0) ?? 0, uid: s(1), label: s(2),
            upTime: t(3), upDelay: t(4), downTime: t(5), downDelay: t(6),
            followTime: t(20), hangTime: t(21),
            mark: s(16), block: s(17), assert: s(18), link: s(19),
            notes: s(27), scene: s(28)
        )
    }

    // active/cue/<list>/<cue>[/<part>] = <progress>, active/cue/text = "...", active/chan = "...", active/wheel/<n>
    private static func parseActivePending(_ p: [String], _ args: [OSCArgument], active: Bool) -> EosEvent? {
        guard let kind = p.first else { return nil }
        switch kind {
        case "cue":
            if p.count == 2, p[1] == "text" {
                let text = args.first?.stringValue ?? ""
                return active ? .activeCueText(text) : .pendingCueText(text)
            }
            if p.count >= 3, let list = Int(p[1]) {
                let number = p[2]
                return active
                    ? .activeCue(list: list, number: number, progress: args.first?.floatValue ?? 0)
                    : .pendingCue(list: list, number: number)
            }
            if p.count == 1 || (p.count == 2 && p[1].isEmpty) {
                return active ? .activeCue(list: nil, number: nil, progress: 0) : .pendingCue(list: nil, number: nil)
            }
        case "chan" where active:
            return .activeChannel(text: args.first?.stringValue ?? "")
        case "wheel" where active:
            guard p.count >= 2, let index = Int(p[1]) else { return nil }
            return .wheel(index: index,
                          name: args.first?.stringValue ?? "",
                          category: args.count > 1 ? (args[1].intValue ?? 0) : 0,
                          value: args.count > 2 ? (args[2].floatValue ?? 0) : 0)
        default:
            break
        }
        return nil
    }
}

/// Helpers for interpreting the free-form `/eos/out/active/chan` string.
public enum EosChannelText {
    /// Leading channel number, e.g. "12 [50] Front Wash @ Pr 3" -> 12.
    public static func channelNumber(_ text: String) -> Int? {
        let digits = text.drop(while: { $0 == " " }).prefix(while: { $0.isNumber })
        return Int(digits)
    }

    /// Preset/palette reference if present, e.g. "Pr 3", "Preset 12", "IP 2".
    public static func reference(_ text: String) -> String {
        let pattern = #"\b(Preset|Pr|IP|FP|CP|BP)\s*\d+(\.\d+)?"#
        guard let range = text.range(of: pattern, options: .regularExpression) else { return "" }
        return String(text[range])
    }

    /// Intensity shown in brackets, e.g. "12 [50] ..." -> 50, "[FL]" -> 100.
    public static func intensity(_ text: String) -> Float? {
        guard let open = text.firstIndex(of: "["), let close = text[open...].firstIndex(of: "]") else { return nil }
        let inner = text[text.index(after: open)..<close].trimmingCharacters(in: .whitespaces)
        if inner.uppercased() == "FL" || inner.uppercased() == "FULL" { return 100 }
        return Float(inner)
    }

    /// Text between the intensity bracket and the "@" reference, used as channel label.
    public static func label(_ text: String) -> String {
        var s = Substring(text)
        if let close = s.firstIndex(of: "]") { s = s[s.index(after: close)...] }
        else { s = s.drop(while: { $0 == " " || $0.isNumber }) }
        if let at = s.firstIndex(of: "@") { s = s[..<at] }
        return s.trimmingCharacters(in: .whitespaces)
    }
}

/// Builders for the requests we send to Eos.
public enum EosRequest {
    public static let subscribe = OSCMessage("/eos/subscribe", [.int(1)])
    public static let ping = OSCMessage("/eos/ping")
    public static func user(_ id: Int) -> OSCMessage { OSCMessage("/eos/user", [.int(Int32(id))]) }
    public static func cueCount(list: Int) -> OSCMessage { OSCMessage("/eos/get/cue/\(list)/count") }
    public static func cue(list: Int, index: Int) -> OSCMessage { OSCMessage("/eos/get/cue/\(list)/index/\(index)") }
    /// Selects a channel on our OSC user; Eos answers with active/chan + active/wheel output.
    public static func selectChannel(_ number: Int) -> OSCMessage { OSCMessage("/eos/chan", [.int(Int32(number))]) }
}
