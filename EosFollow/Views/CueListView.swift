import SwiftUI
import EosKit

struct CueListView: View {
    @Environment(EosStore.self) private var store
    @Binding var follow: Bool

    var body: some View {
        VStack(spacing: 0) {
            header
            ScrollViewReader { proxy in
                List(store.cues) { cue in
                    CueRow(cue: cue,
                           isActive: cue.id == store.activeCueID,
                           isPending: cue.id == store.pendingCueID,
                           progress: store.activeProgress)
                        .id(cue.id)
                        .listRowInsets(EdgeInsets(top: 0, leading: 0, bottom: 0, trailing: 0))
                        .listRowBackground(Color.clear)
                }
                .listStyle(.plain)
                .simultaneousGesture(DragGesture(minimumDistance: 10).onChanged { _ in
                    // Manual scrolling pauses following.
                    if follow { follow = false }
                })
                .overlay {
                    if store.cues.isEmpty { emptyState }
                }
                .overlay(alignment: .bottom) {
                    if !follow && store.activeCueID != nil {
                        Button { follow = true } label: {
                            Label("Follow active cue", systemImage: "scope")
                                .font(.headline)
                                .padding(.horizontal, 16).padding(.vertical, 10)
                                .background(.green.opacity(0.85), in: Capsule())
                                .foregroundStyle(.black)
                        }
                        .padding(.bottom, 12)
                    }
                }
                .onChange(of: store.activeCueID) { scrollToActive(proxy) }
                .onChange(of: follow) { scrollToActive(proxy) }
                .onChange(of: store.cues.count) { scrollToActive(proxy, animated: false) }
            }
        }
    }

    private func scrollToActive(_ proxy: ScrollViewProxy, animated: Bool = true) {
        guard follow, let id = store.activeCueID, store.cues.contains(where: { $0.id == id }) else { return }
        if animated {
            withAnimation(.easeInOut(duration: 0.35)) { proxy.scrollTo(id, anchor: .center) }
        } else {
            proxy.scrollTo(id, anchor: .center)
        }
    }

    private var header: some View {
        VStack(alignment: .leading, spacing: 4) {
            HStack {
                Text("Cue List \(store.displayedList)").font(.headline)
                if store.isLoadingCues { ProgressView().controlSize(.small) }
                Spacer()
                Text("\(store.cues.count) cues").font(.caption).foregroundStyle(.secondary)
            }
            if !store.activeText.isEmpty {
                Label(store.activeText, systemImage: "play.fill")
                    .font(.subheadline.monospacedDigit())
                    .foregroundStyle(.green)
                    .lineLimit(1)
            }
            if !store.pendingText.isEmpty {
                Label(store.pendingText, systemImage: "forward.end.fill")
                    .font(.subheadline.monospacedDigit())
                    .foregroundStyle(.orange)
                    .lineLimit(1)
            }
        }
        .padding(.horizontal)
        .padding(.vertical, 8)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(.bar)
    }

    @ViewBuilder private var emptyState: some View {
        if store.isConnected {
            ContentUnavailableView(store.isLoadingCues ? "Loading cues…" : "No cues",
                                   systemImage: "list.number")
        } else {
            ContentUnavailableView("Not connected", systemImage: "wifi.slash",
                                   description: Text("Set the console address in Settings."))
        }
    }
}

struct CueRow: View {
    let cue: Cue
    let isActive: Bool
    let isPending: Bool
    let progress: Float

    var body: some View {
        HStack(alignment: .firstTextBaseline, spacing: 12) {
            Text(cue.displayNumber)
                .font(.title3.monospacedDigit().bold())
                .frame(width: 72, alignment: .trailing)

            VStack(alignment: .leading, spacing: 2) {
                Text(cue.label.isEmpty ? " " : cue.label)
                    .font(.body.weight(isActive ? .semibold : .regular))
                    .lineLimit(2)
                if !cue.scene.isEmpty || !cue.notes.isEmpty {
                    Text([cue.scene, cue.notes].filter { !$0.isEmpty }.joined(separator: " · "))
                        .font(.caption)
                        .foregroundStyle(.secondary)
                        .lineLimit(1)
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)

            times
        }
        .padding(.vertical, 10)
        .padding(.horizontal, 12)
        .background(background)
        .overlay(alignment: .bottom) {
            if isActive {
                GeometryReader { geo in
                    Rectangle().fill(.green)
                        .frame(width: geo.size.width * CGFloat(progress), height: 3)
                }
                .frame(height: 3)
            }
        }
        .overlay {
            if isPending {
                RoundedRectangle(cornerRadius: 6).strokeBorder(.orange, lineWidth: 2)
            }
        }
    }

    private var background: some View {
        Group {
            if isActive { Color.green.opacity(0.22) } else { Color.clear }
        }
    }

    private var times: some View {
        VStack(alignment: .trailing, spacing: 2) {
            HStack(spacing: 8) {
                timeLabel("arrow.up", cue.upTime)
                timeLabel("arrow.down", cue.downTime)
            }
            HStack(spacing: 6) {
                if let d = cue.upDelay, d > 0 { badge("D \(EosTime.format(d))", .blue) }
                if let f = cue.followTime { badge("F \(EosTime.format(f))", .purple) }
                if let h = cue.hangTime { badge("H \(EosTime.format(h))", .pink) }
                if !cue.mark.isEmpty { badge("M", .yellow) }
                if !cue.block.isEmpty { badge("B", .red) }
            }
        }
        .font(.callout.monospacedDigit())
    }

    @ViewBuilder private func timeLabel(_ icon: String, _ ms: Int?) -> some View {
        if let ms {
            HStack(spacing: 2) {
                Image(systemName: icon).font(.caption2)
                Text(EosTime.format(ms))
            }
        }
    }

    private func badge(_ text: String, _ color: Color) -> some View {
        Text(text)
            .font(.caption2.bold().monospacedDigit())
            .padding(.horizontal, 5).padding(.vertical, 1)
            .background(color.opacity(0.3), in: RoundedRectangle(cornerRadius: 4))
    }
}
