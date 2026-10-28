import Foundation
import EosKit

/// Eos has no OSC request for "level of channel N". Instead, working as a dedicated OSC user,
/// we select each monitored channel in turn and read back the implicit output
/// (`/eos/out/active/chan` text and the intensity wheel).
@MainActor
final class ChannelPoller {
    private unowned let store: EosStore
    private var task: Task<Void, Never>?
    /// Channel that the latest `/eos/out/active/chan` message described.
    private var reportedChannel: Int?

    init(store: EosStore) {
        self.store = store
    }

    func start() {
        stop()
        task = Task { [weak self] in
            while !Task.isCancelled {
                guard let self else { return }
                let numbers = self.store.channels.map(\.number)
                if numbers.isEmpty {
                    try? await Task.sleep(for: .seconds(1))
                    continue
                }
                for number in numbers {
                    guard !Task.isCancelled else { return }
                    self.store.send(EosRequest.selectChannel(number))
                    let interval = max(50, self.store.settings.pollInterval)
                    try? await Task.sleep(for: .milliseconds(interval))
                }
            }
        }
    }

    func stop() {
        task?.cancel()
        task = nil
        reportedChannel = nil
    }

    func handle(_ event: EosEvent) {
        switch event {
        case .activeChannel(let text):
            guard let number = EosChannelText.channelNumber(text) else {
                reportedChannel = nil
                return
            }
            reportedChannel = number
            store.updateChannel(number) { channel in
                channel.label = EosChannelText.label(text)
                channel.reference = EosChannelText.reference(text)
                if let level = EosChannelText.intensity(text) { channel.intensity = level }
            }
        case .wheel(_, let name, _, let value):
            guard let number = reportedChannel, name.lowercased().hasPrefix("intens") else { return }
            store.updateChannel(number) { $0.intensity = value }
        default:
            break
        }
    }
}
