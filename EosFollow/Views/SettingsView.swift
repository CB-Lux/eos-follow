import SwiftUI
import EosKit

struct SettingsView: View {
    @Environment(EosStore.self) private var store
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        @Bindable var settings = store.settings
        NavigationStack {
            Form {
                Section {
                    TextField("Console IP (e.g. 10.101.100.101)", text: $settings.host)
                        .keyboardType(.numbersAndPunctuation)
                        .textInputAutocapitalization(.never)
                        .autocorrectionDisabled()
                    Stepper("OSC user: \(settings.oscUser)", value: $settings.oscUser, in: 0...999)
                } header: {
                    Text("Console")
                } footer: {
                    Text("On the console enable Setup › System › Show Control › OSC › OSC TCP Format \"1.1\" (port 3037). A dedicated OSC user keeps this app off the operator's command line.")
                }

                Section("Cue list") {
                    Picker("List", selection: $settings.cueList) {
                        Text("Follow active list").tag(0)
                        ForEach(1...20, id: \.self) { Text("Cue list \($0)").tag($0) }
                    }
                }

                Section {
                    TextField("e.g. 1-10, 21, 50", text: $settings.channelsText)
                        .keyboardType(.numbersAndPunctuation)
                        .autocorrectionDisabled()
                    Toggle("Poll channel levels", isOn: $settings.pollChannels)
                    Stepper("Interval: \(settings.pollInterval) ms / channel",
                            value: $settings.pollInterval, in: 50...1000, step: 50)
                } header: {
                    Text("Channels (\(settings.channels.count))")
                } footer: {
                    Text("Levels are read by selecting each channel in turn on the app's OSC user, so they refresh every \(refreshSeconds) s. Good for monitoring, not frame-accurate.")
                }
            }
            .navigationTitle("Settings")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .confirmationAction) {
                    Button("Connect") {
                        store.applySettings()
                        store.disconnect()
                        store.connect()
                        dismiss()
                    }
                    .disabled(settings.host.trimmingCharacters(in: .whitespaces).isEmpty)
                }
                ToolbarItem(placement: .cancellationAction) {
                    Button("Done") {
                        store.applySettings()
                        dismiss()
                    }
                }
            }
        }
    }

    private var refreshSeconds: String {
        let seconds = Double(store.settings.channels.count * store.settings.pollInterval) / 1000
        return String(format: "%.1f", seconds)
    }
}
