import Foundation
import Observation
import EosKit

/// App state fed by the Eos connection.
@MainActor
@Observable
final class EosStore {
    let settings: AppSettings

    private(set) var connectionState: EosConnection.State = .disconnected
    private(set) var showName = ""

    /// List currently displayed.
    private(set) var displayedList = 1
    private(set) var cues: [Cue] = []
    private(set) var isLoadingCues = false

    private(set) var activeCueID: String?
    private(set) var activeProgress: Float = 0
    private(set) var activeText = ""
    private(set) var pendingCueID: String?
    private(set) var pendingText = ""

    var channels: [ChannelState] = []

    @ObservationIgnored private let connection: EosConnection
    @ObservationIgnored private var poller: ChannelPoller!
    @ObservationIgnored private var incoming: [String: Cue] = [:]
    @ObservationIgnored private var expectedCount = 0
    @ObservationIgnored private var refetchTask: Task<Void, Never>?
    @ObservationIgnored private var pingTask: Task<Void, Never>?
    @ObservationIgnored private var lastReceived = Date()

    init(settings: AppSettings) {
        self.settings = settings
        self.connection = EosConnection()
        self.poller = ChannelPoller(store: self)
        connection.onStateChange = { [weak self] in self?.connectionStateChanged($0) }
        connection.onMessage = { [weak self] in self?.handle($0) }
        applyChannelSettings()
    }

    // MARK: Connection

    func connect() {
        displayedList = settings.cueList > 0 ? settings.cueList : displayedList
        connection.connect(host: settings.host.trimmingCharacters(in: .whitespaces))
    }

    func disconnect() {
        connection.disconnect()
        poller.stop()
        pingTask?.cancel()
    }

    var isConnected: Bool { connectionState == .connected }

    private func connectionStateChanged(_ state: EosConnection.State) {
        connectionState = state
        if state == .connected {
            lastReceived = Date()
            send(EosRequest.user(settings.oscUser))
            send(EosRequest.subscribe)
            send(EosRequest.ping)
            fetchCues()
            startPing()
            if settings.pollChannels { poller.start() }
        } else {
            poller.stop()
            pingTask?.cancel()
        }
    }

    func send(_ message: OSCMessage) { connection.send(message) }

    private func startPing() {
        pingTask?.cancel()
        pingTask = Task { [weak self] in
            while !Task.isCancelled {
                try? await Task.sleep(for: .seconds(5))
                guard let self, !Task.isCancelled else { return }
                if Date().timeIntervalSince(self.lastReceived) > 15 {
                    // Console went silent: reconnect.
                    self.connection.disconnect()
                    self.connect()
                    return
                }
                self.send(EosRequest.ping)
            }
        }
    }

    // MARK: Settings

    /// Call after settings changed.
    func applySettings() {
        applyChannelSettings()
        if settings.cueList > 0, settings.cueList != displayedList {
            displayedList = settings.cueList
            fetchCues()
        }
        if isConnected {
            send(EosRequest.user(settings.oscUser))
            if settings.pollChannels { poller.start() } else { poller.stop() }
        }
    }

    private func applyChannelSettings() {
        let existing = Dictionary(uniqueKeysWithValues: channels.map { ($0.number, $0) })
        channels = settings.channels.map { existing[$0] ?? ChannelState(number: $0) }
    }

    // MARK: Cues

    func fetchCues() {
        guard isConnected else { return }
        incoming = [:]
        expectedCount = 0
        isLoadingCues = true
        send(EosRequest.cueCount(list: displayedList))
    }

    private func scheduleRefetch() {
        refetchTask?.cancel()
        refetchTask = Task { [weak self] in
            try? await Task.sleep(for: .milliseconds(300))
            guard !Task.isCancelled else { return }
            self?.fetchCues()
        }
    }

    private func publishIncoming() {
        cues = incoming.values.sorted { ($0.index, $0.sortKey, $0.part) < ($1.index, $1.sortKey, $1.part) }
        isLoadingCues = false
    }

    func cue(withID id: String?) -> Cue? {
        guard let id else { return nil }
        return cues.first { $0.id == id }
    }

    // MARK: Incoming

    private func handle(_ message: OSCMessage) {
        lastReceived = Date()
        guard let event = EosParser.parse(message) else { return }
        switch event {
        case .ping:
            break
        case .showName(let name):
            showName = name
        case .cueCount(let list, let count):
            guard list == displayedList else { return }
            expectedCount = count
            if count == 0 {
                publishIncoming()
            } else {
                for i in 0..<count { send(EosRequest.cue(list: list, index: i)) }
            }
        case .cue(let cue):
            guard cue.list == displayedList else { return }
            incoming[cue.id] = cue
            if isLoadingCues {
                if incoming.count >= expectedCount { publishIncoming() }
            } else {
                publishIncoming()
            }
        case .cueListChanged(let list):
            if list == displayedList { scheduleRefetch() }
        case .activeCue(let list, let number, let progress):
            if let list, let number {
                activeCueID = Cue.id(list: list, number: number, part: 0)
                activeProgress = max(0, min(1, progress))
                if settings.cueList == 0, list != displayedList {
                    displayedList = list
                    fetchCues()
                }
            } else {
                activeCueID = nil
                activeProgress = 0
            }
        case .activeCueText(let text):
            activeText = text
        case .pendingCue(let list, let number):
            pendingCueID = (list != nil && number != nil) ? Cue.id(list: list!, number: number!, part: 0) : nil
        case .pendingCueText(let text):
            pendingText = text
        case .activeChannel, .wheel:
            poller.handle(event)
        }
    }

    // MARK: Channels

    func updateChannel(_ number: Int, _ update: (inout ChannelState) -> Void) {
        guard let i = channels.firstIndex(where: { $0.number == number }) else { return }
        var channel = channels[i]
        update(&channel)
        guard channel != channels[i] else { return }
        channel.updatedAt = Date()
        channels[i] = channel
    }
}
