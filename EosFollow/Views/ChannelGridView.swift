import SwiftUI
import EosKit

struct ChannelGridView: View {
    @Environment(EosStore.self) private var store

    private let columns = [GridItem(.adaptive(minimum: 84), spacing: 8)]

    var body: some View {
        VStack(spacing: 0) {
            HStack {
                Text("Channels").font(.headline)
                Spacer()
                if !store.settings.pollChannels {
                    Text("Polling off").font(.caption).foregroundStyle(.secondary)
                }
            }
            .padding(.horizontal)
            .padding(.vertical, 8)
            .background(.bar)

            ScrollView {
                LazyVGrid(columns: columns, spacing: 8) {
                    ForEach(store.channels) { ChannelTile(channel: $0) }
                }
                .padding(8)
            }
        }
    }
}

struct ChannelTile: View {
    let channel: ChannelState

    var body: some View {
        VStack(alignment: .leading, spacing: 2) {
            HStack {
                Text("\(channel.number)").font(.caption.bold().monospacedDigit())
                Spacer()
                if !channel.reference.isEmpty {
                    Text(channel.reference)
                        .font(.caption2.bold())
                        .padding(.horizontal, 4)
                        .background(.cyan.opacity(0.35), in: RoundedRectangle(cornerRadius: 3))
                }
            }
            Text(levelText)
                .font(.title2.bold().monospacedDigit())
                .frame(maxWidth: .infinity, alignment: .center)
                .foregroundStyle(level > 0 ? Color.primary : Color.secondary)
            Text(channel.label.isEmpty ? " " : channel.label)
                .font(.caption2)
                .foregroundStyle(.secondary)
                .lineLimit(1)
        }
        .padding(6)
        .background {
            ZStack(alignment: .bottom) {
                RoundedRectangle(cornerRadius: 8).fill(Color(.secondarySystemBackground))
                GeometryReader { geo in
                    Rectangle()
                        .fill(Color.yellow.opacity(0.35))
                        .frame(height: geo.size.height * CGFloat(level / 100))
                        .frame(maxHeight: .infinity, alignment: .bottom)
                }
                .clipShape(RoundedRectangle(cornerRadius: 8))
            }
        }
        .animation(.easeOut(duration: 0.3), value: level)
    }

    private var level: Float { min(100, max(0, channel.intensity ?? 0)) }

    private var levelText: String {
        guard let intensity = channel.intensity else { return "--" }
        if intensity >= 99.95 { return "FL" }
        return String(Int(intensity.rounded()))
    }
}
