import Foundation
import Observation
import EosKit

/// User settings, persisted in UserDefaults.
@Observable
final class AppSettings {
    private let defaults = UserDefaults.standard

    /// Console IP address or hostname.
    var host: String { didSet { defaults.set(host, forKey: "host") } }
    /// OSC user the app works as. A dedicated user keeps channel polling off the operator's command line.
    var oscUser: Int { didSet { defaults.set(oscUser, forKey: "oscUser") } }
    /// Cue list to show; 0 = follow whichever list has the active cue.
    var cueList: Int { didSet { defaults.set(cueList, forKey: "cueList") } }
    /// Channels to monitor, e.g. "1-10, 21, 50".
    var channelsText: String { didSet { defaults.set(channelsText, forKey: "channelsText") } }
    /// Delay between polled channels, in milliseconds.
    var pollInterval: Int { didSet { defaults.set(pollInterval, forKey: "pollInterval") } }
    var pollChannels: Bool { didSet { defaults.set(pollChannels, forKey: "pollChannels") } }

    init() {
        defaults.register(defaults: [
            "host": "",
            "oscUser": 99,
            "cueList": 0,
            "channelsText": "1-10",
            "pollInterval": 150,
            "pollChannels": true,
        ])
        host = defaults.string(forKey: "host") ?? ""
        oscUser = defaults.integer(forKey: "oscUser")
        cueList = defaults.integer(forKey: "cueList")
        channelsText = defaults.string(forKey: "channelsText") ?? ""
        pollInterval = defaults.integer(forKey: "pollInterval")
        pollChannels = defaults.bool(forKey: "pollChannels")
    }

    var channels: [Int] { ChannelListParser.parse(channelsText) }
}
