// GPL-3.0. Exercise the actual --settings entry point in a logged-in GUI session.
// An offscreen NSWindow can render correctly while hidden behind the terminal.
import AppKit
import CoreGraphics

func verifyLaunch() throws -> Bool {
    let files = FileManager.default
    let home = files.temporaryDirectory.appendingPathComponent(UUID().uuidString)
    try files.createDirectory(at: home, withIntermediateDirectories: true)
    defer { try? files.removeItem(at: home) }

    let process = Process()
    process.executableURL = URL(fileURLWithPath: CommandLine.arguments[1])
    process.arguments = ["--settings"]
    var environment = ProcessInfo.processInfo.environment
    environment["CFFIXED_USER_HOME"] = home.path
    environment["HOME"] = home.path
    process.environment = environment
    try process.run()
    defer {
        if process.isRunning { process.terminate() }
        process.waitUntilExit()
    }

    let deadline = Date(timeIntervalSinceNow: 10)
    while process.isRunning && Date() < deadline {
        RunLoop.main.run(until: Date(timeIntervalSinceNow: 0.05))
        guard let app = NSWorkspace.shared.frontmostApplication,
              app.processIdentifier == process.processIdentifier,
              app.activationPolicy == .regular,
              let windows = CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements],
                  kCGNullWindowID) as? [[String: Any]] else { continue }
        // Only inspect this process's geometry. No screen capture or window titles.
        for window in windows where window[kCGWindowOwnerPID as String] as? pid_t == process.processIdentifier {
            guard window[kCGWindowLayer as String] as? Int == 0,
                  let bounds = window[kCGWindowBounds as String] as? [String: Double],
                  (bounds["Width"] ?? 0) >= 500, (bounds["Height"] ?? 0) >= 400 else { continue }
            return true
        }
    }
    return false
}

guard try verifyLaunch() else {
    fputs("FAIL: --settings did not show an active foreground window\n", stderr)
    exit(1)
}
print("OK: --settings is in the foreground with a visible window")
