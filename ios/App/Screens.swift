// The screens around the games: connecting, the list of games, loading.
import SwiftUI

extension Color {
    static let backdrop = Color(red: 0.043, green: 0.122, blue: 0.145), panel = Color(red: 0.11, green: 0.24, blue: 0.27), rim = Color(red: 0.24, green: 0.45, blue: 0.47)
    static let sun = Color(red: 1, green: 0.80, blue: 0.28), coral = Color(red: 1, green: 0.48, blue: 0.38), mint = Color(red: 0.55, green: 0.90, blue: 0.75), sky = Color(red: 0.55, green: 0.82, blue: 1)
    static let ink = Color(red: 0.04, green: 0.12, blue: 0.14)
}

extension Font {
    static func round(_ size: CGFloat, _ w: Font.Weight = .bold) -> Font { .system(size: size, weight: w, design: .rounded) }
}

struct BigButton: ButtonStyle {
    var color = Color.sun
    func makeBody(configuration c: Configuration) -> some View {
        c.label.font(.system(.title3, design: .rounded, weight: .bold)).foregroundStyle(Color.ink)
            .padding(.horizontal, 28).frame(minHeight: 60)
            .background(color, in: .rect(cornerRadius: 20))
            .scaleEffect(c.isPressed ? 0.95 : 1)
    }
}

struct ConnectView: View {
    @Environment(Board.self) private var board
    @Environment(\.openURL) private var openURL

    private var words: (icon: String, title: String, help: String) {
        switch board.link {
        case .declined: ("hand.raised.fill", "Your iPhone did not join", "Tap Try again. When your iPhone asks to join PocketArcade, tap Join.")
        case .notFound: ("powerplug.fill", "Can't find your arcade", "Plug it in and keep it close. Then tap Try again.")
        case .noAnswer: ("moon.zzz.fill", "Your arcade is not answering", "Unplug it, plug it back in and wait a moment. This screen keeps trying.")
        case .blocked: ("lock.fill", "Local Network is off", "Open Settings and turn on Local Network for Pocket Arcade.")
        default: board.wasConnected
            ? ("antenna.radiowaves.left.and.right", "Getting your arcade back", "Your game will pause by itself. Keep your iPhone close.")
            : ("antenna.radiowaves.left.and.right", "Looking for your arcade", "Turn it on and keep it close. If your iPhone asks to join PocketArcade, tap Join.")
        }
    }

    var body: some View {
        GeometryReader { g in
            ScrollView {
                VStack(spacing: 16) {
                    Image(systemName: words.icon).font(.system(size: 52)).foregroundStyle(Color.sun).accessibilityHidden(true)
                    Text(words.title).font(.system(.title, design: .rounded, weight: .heavy)).accessibilityIdentifier("connectTitle").accessibilityAddTraits(.isHeader)
                    Text(words.help).font(.system(.title3, design: .rounded)).foregroundStyle(.white.opacity(0.85)).frame(maxWidth: 460)
                    if board.link == .looking { ProgressView().controlSize(.large).tint(.white).padding(.top, 8) }
                    else if board.link == .blocked {
                        Button("Open Settings") { openURL(URL(string: UIApplication.openSettingsURLString)!) }.buttonStyle(BigButton())
                    } else {
                        Button("Try again") { board.tryAgain() }.buttonStyle(BigButton()).accessibilityIdentifier("tryAgain")
                    }
                }
                .multilineTextAlignment(.center).foregroundStyle(.white).padding(24)
                .frame(maxWidth: .infinity, minHeight: g.size.height)
            }
            .scrollBounceBehavior(.basedOnSize)
        }
    }
}

struct LoadingView: View {
    @Environment(Board.self) private var board
    let progress: Double

    var body: some View {
        VStack(spacing: 20) {
            Text(progress < 1 ? "Loading your game" : "Almost ready").font(.system(.title, design: .rounded, weight: .heavy))
            ProgressView(value: progress).tint(.sun).scaleEffect(y: 3).frame(maxWidth: 420).accessibilityIdentifier("loadProgress")
            Text("\(Int(progress * 100))%").font(.system(.title2, design: .rounded, weight: .bold)).monospacedDigit()
            Button("Stop") { board.stopLoading() }.buttonStyle(BigButton(color: .coral)).accessibilityIdentifier("stopLoading")
                .opacity(progress < 1 ? 1 : 0).disabled(progress >= 1)          // all sent: the board keeps it now
        }
        .foregroundStyle(.white).padding(28)
    }
}

struct HomeView: View {
    @Environment(Board.self) private var board
    @Binding var picking: Bool
    @Binding var padInMenu: Bool

    var body: some View {
        let s = board.state
        ScrollView {
            VStack(alignment: .leading, spacing: 16) {
                HStack {
                    Text("Pocket Arcade").font(.system(.largeTitle, design: .rounded, weight: .heavy)).minimumScaleFactor(0.6).lineLimit(1).accessibilityAddTraits(.isHeader)
                    Spacer()
                    Button { padInMenu = true } label: {
                        Label("Buttons", systemImage: "dpad.fill").font(.system(.headline, design: .rounded)).padding(.horizontal, 14).frame(minHeight: 48)
                            .background(Color.panel, in: .capsule)
                    }
                    .accessibilityIdentifier("showButtons").accessibilityHint("Shows the buttons, to pick a game on the little screen")
                }
                if !s.err.isEmpty { Text(s.err).font(.system(.headline, design: .rounded)).foregroundStyle(Color.coral).accessibilityIdentifier("boardError") }
                LazyVGrid(columns: [GridItem(.adaptive(minimum: 270), spacing: 14)], spacing: 14) {
                    card("doom", "Doom", "Explore and fight", "flame.fill", .coral) { board.play("doom") }
                    card("bricks", "Brickfall", s.best > 0 ? "Best score \(s.best)" : "Fill the rows", "square.grid.3x3.bottomright.filled", .sun) { board.play("bricks") }
                    card("sleigh", "Sleigh Run", "Fly past the candy canes", "snowflake", .sky) { board.play("sleigh") }
                    if !s.rom.isEmpty { card("gb", s.rom, "Your loaded game", "gamecontroller.fill", .mint) { board.play("gb") } }
                    card("load", s.rom.isEmpty ? "Load a game" : "Load another game", "Pick a Game Boy or NES file", "folder.fill", .white) { picking = true }
                }
                .disabled(board.starting != nil)
            }
            .foregroundStyle(.white).padding(20)
        }
    }

    private func card(_ id: String, _ title: String, _ about: String, _ icon: String, _ color: Color, _ go: @escaping () -> Void) -> some View {
        Button(action: go) {
            HStack(spacing: 16) {
                Image(systemName: icon).font(.system(size: 32, weight: .bold)).foregroundStyle(Color.ink)
                    .frame(width: 68, height: 68).background(color, in: .rect(cornerRadius: 20))
                VStack(alignment: .leading, spacing: 2) {
                    Text(title).font(.system(.title2, design: .rounded, weight: .heavy)).lineLimit(2).minimumScaleFactor(0.7)
                    Text(board.starting == id ? "Starting..." : about).font(.system(.body, design: .rounded)).foregroundStyle(.white.opacity(0.8))
                }
                .multilineTextAlignment(.leading)
                Spacer(minLength: 0)
            }
            .padding(14).frame(maxWidth: .infinity, minHeight: 96)
            .background(Color.panel, in: .rect(cornerRadius: 28))
        }
        .buttonStyle(.plain).accessibilityElement(children: .combine).accessibilityIdentifier("game.\(id)")
    }
}
