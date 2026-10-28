import Foundation
import Network
import EosKit

/// TCP connection to an Eos console using OSC 1.1 (SLIP framing, port 3037).
/// Reconnects automatically. All callbacks are delivered on the main actor.
@MainActor
final class EosConnection {
    enum State: Equatable {
        case disconnected
        case connecting
        case connected
        case failed(String)
    }

    var onStateChange: ((State) -> Void)?
    var onMessage: ((OSCMessage) -> Void)?

    private var connection: NWConnection?
    private var decoder = SLIP.Decoder()
    private var host = ""
    private var port: UInt16 = 3037
    private var shouldRun = false
    private var reconnectTask: Task<Void, Never>?
    private let queue = DispatchQueue(label: "eos.connection")

    private(set) var state: State = .disconnected {
        didSet { if state != oldValue { onStateChange?(state) } }
    }

    func connect(host: String, port: UInt16 = 3037) {
        self.host = host
        self.port = port
        shouldRun = true
        open()
    }

    func disconnect() {
        shouldRun = false
        reconnectTask?.cancel()
        connection?.cancel()
        connection = nil
        state = .disconnected
    }

    func send(_ message: OSCMessage) {
        guard let connection, state == .connected else { return }
        connection.send(content: SLIP.encode(message.encoded()), completion: .contentProcessed { _ in })
    }

    private func open() {
        reconnectTask?.cancel()
        connection?.cancel()
        decoder = SLIP.Decoder()

        guard !host.isEmpty, let nwPort = NWEndpoint.Port(rawValue: port) else {
            state = .failed("No console address")
            return
        }
        let tcp = NWProtocolTCP.Options()
        tcp.noDelay = true
        tcp.enableKeepalive = true
        let conn = NWConnection(host: NWEndpoint.Host(host), port: nwPort, using: NWParameters(tls: nil, tcp: tcp))
        connection = conn
        state = .connecting

        conn.stateUpdateHandler = { [weak self] newState in
            Task { @MainActor in self?.handle(newState, for: conn) }
        }
        conn.start(queue: queue)
    }

    private func handle(_ newState: NWConnection.State, for conn: NWConnection) {
        guard conn === connection else { return }
        switch newState {
        case .ready:
            state = .connected
            receive(on: conn)
        case .waiting(let error):
            state = .failed(error.localizedDescription)
            scheduleReconnect()
        case .failed(let error):
            state = .failed(error.localizedDescription)
            scheduleReconnect()
        case .cancelled:
            if shouldRun { scheduleReconnect() }
        default:
            break
        }
    }

    private func receive(on conn: NWConnection) {
        conn.receive(minimumIncompleteLength: 1, maximumLength: 65536) { [weak self] data, _, isComplete, error in
            Task { @MainActor in
                guard let self, conn === self.connection else { return }
                if let data, !data.isEmpty {
                    for packet in self.decoder.feed(data) {
                        for message in OSCMessage.decodePacket(packet) { self.onMessage?(message) }
                    }
                }
                if isComplete || error != nil {
                    self.state = .failed(error?.localizedDescription ?? "Connection closed")
                    self.scheduleReconnect()
                } else {
                    self.receive(on: conn)
                }
            }
        }
    }

    private func scheduleReconnect() {
        guard shouldRun else { return }
        reconnectTask?.cancel()
        reconnectTask = Task { [weak self] in
            try? await Task.sleep(for: .seconds(2))
            guard !Task.isCancelled, let self, self.shouldRun else { return }
            self.open()
        }
    }
}
