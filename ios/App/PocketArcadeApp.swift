import SwiftUI
import UniformTypeIdentifiers

@main struct PocketArcadeApp: App {
    @UIApplicationDelegateAdaptor private var delegate: AppDelegate
    @Environment(\.scenePhase) private var phase
    @State private var board = Board()

    var body: some Scene {
        WindowGroup {
            RootView().environment(board).preferredColorScheme(.dark)
        }
        .onChange(of: phase, initial: true) {
            switch phase {
            case .active: board.wake()
            case .background: board.sleep()
            default: board.release()                 // a call or Control Center: let go of the buttons
            }
        }
    }
}

final class AppDelegate: NSObject, UIApplicationDelegate {
    func application(_ a: UIApplication, supportedInterfaceOrientationsFor w: UIWindow?) -> UIInterfaceOrientationMask { OrientationLock.shared.mask }
}

/// Keeps the screen the way it is while the phone is being tilted.
@MainActor final class OrientationLock {
    static let shared = OrientationLock()
    private(set) var mask = UIInterfaceOrientationMask.allButUpsideDown
    private var scene: UIWindowScene? { UIApplication.shared.connectedScenes.first as? UIWindowScene }
    var current: UIInterfaceOrientation { scene?.effectiveGeometry.interfaceOrientation ?? .portrait }

    var locked = false {
        didSet {
            mask = locked ? UIInterfaceOrientationMask(rawValue: 1 << current.rawValue) : .allButUpsideDown
            scene?.windows.first?.rootViewController?.setNeedsUpdateOfSupportedInterfaceOrientations()
        }
    }
}

struct RootView: View {
    @Environment(Board.self) private var board
    @State private var picking = false
    @State private var padInMenu = false

    var body: some View {
        @Bindable var board = board
        ZStack {
            Color.backdrop.ignoresSafeArea()
            if let p = board.loading { LoadingView(progress: p) }
            else if board.link != .connected { ConnectView() }
            else if board.state.game == "menu" && !padInMenu { HomeView(picking: $picking, padInMenu: $padInMenu) }
            else { PadView(padInMenu: $padInMenu).id(board.doom) }
        }
        .statusBarHidden()
        .onChange(of: board.state.game) { padInMenu = false }
        .fileImporter(isPresented: $picking, allowedContentTypes: [.data]) { board.load($0) }
        .alert("Not loaded", isPresented: Binding { board.problem != nil } set: { if !$0 { board.problem = nil } }) {
            Button("OK") {}
        } message: { Text(board.problem ?? "") }
    }
}
