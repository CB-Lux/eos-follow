import SwiftUI

struct RootView: View {
    @Environment(EosStore.self) private var store
    @Environment(\.horizontalSizeClass) private var sizeClass
    @Environment(\.scenePhase) private var scenePhase
    @State private var showSettings = false
    @State private var follow = true

    var body: some View {
        NavigationStack {
            content
                .navigationTitle(store.showName.isEmpty ? "Eos Follow" : store.showName)
                .navigationBarTitleDisplayMode(.inline)
                .toolbar {
                    ToolbarItem(placement: .topBarLeading) { ConnectionBadge(state: store.connectionState) }
                    ToolbarItemGroup(placement: .topBarTrailing) {
                        Toggle(isOn: $follow) { Label("Follow", systemImage: "scope") }
                            .toggleStyle(.button)
                        Button { showSettings = true } label: { Label("Settings", systemImage: "gearshape") }
                    }
                }
        }
        .sheet(isPresented: $showSettings) { SettingsView() }
        .onAppear {
            if store.settings.host.isEmpty { showSettings = true } else { store.connect() }
        }
        .onChange(of: scenePhase) { _, phase in
            switch phase {
            case .active: if !store.settings.host.isEmpty, !store.isConnected { store.connect() }
            case .background: store.disconnect()
            default: break
            }
        }
        .onChange(of: store.isConnected, initial: true) { _, connected in
            // Keep the screen on while following a show.
            UIApplication.shared.isIdleTimerDisabled = connected
        }
    }

    @ViewBuilder private var content: some View {
        if sizeClass == .regular {
            HStack(spacing: 0) {
                CueListView(follow: $follow)
                if !store.channels.isEmpty {
                    Divider()
                    ChannelGridView()
                        .frame(width: 380)
                }
            }
        } else {
            VStack(spacing: 0) {
                CueListView(follow: $follow)
                if !store.channels.isEmpty {
                    Divider()
                    ChannelGridView()
                        .frame(height: 220)
                }
            }
        }
    }
}

struct ConnectionBadge: View {
    let state: EosConnection.State

    var body: some View {
        HStack(spacing: 6) {
            Circle().fill(color).frame(width: 10, height: 10)
            Text(text).font(.caption).foregroundStyle(.secondary).lineLimit(1)
        }
    }

    private var color: Color {
        switch state {
        case .connected: .green
        case .connecting: .yellow
        case .disconnected: .gray
        case .failed: .red
        }
    }

    private var text: String {
        switch state {
        case .connected: "Online"
        case .connecting: "Connecting…"
        case .disconnected: "Offline"
        case .failed: "Retrying…"
        }
    }
}
