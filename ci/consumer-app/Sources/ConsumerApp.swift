import SwiftUI
import IrisCore

// Smallest possible app that links and embeds IrisCore. Used by CI to prove the package
// can be consumed without workarounds.
@main
struct ConsumerApp: App {
    var body: some Scene {
        WindowGroup {
            Text("IrisCore \(IrisAnalyzer.version), passport bytes: \(IrisAnalyzer().buildPassport().utf8.count)")
        }
    }
}
