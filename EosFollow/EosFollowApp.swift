import SwiftUI

@main
struct EosFollowApp: App {
    @State private var store = EosStore(settings: AppSettings())

    var body: some Scene {
        WindowGroup {
            RootView()
                .environment(store)
                .preferredColorScheme(.dark)
        }
    }
}
