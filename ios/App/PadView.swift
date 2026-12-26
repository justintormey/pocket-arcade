// The controller. One view catches every finger and works out the buttons from where the fingers
// are right now (and which control each one touched first), so a button can't stay stuck when a finger slides off or iOS takes the touch.
import SwiftUI

struct PadView: View {
    @Environment(Board.self) private var board
    @Environment(\.verticalSizeClass) private var vertical
    @Binding var padInMenu: Bool
    @State private var fingers: [ObjectIdentifier: Finger] = [:]
    private let buzz = UIImpactFeedbackGenerator(style: .medium)

    var body: some View {
        VStack(spacing: 12) {
            topBar
            GeometryReader { g in
                let layout = PadLayout(size: g.size, doom: board.doom, bricks: bricks), down = Array(fingers.values)
                let dir = layout.direction(down)
                ZStack {
                    ForEach(layout.zones) { z in
                        Group {
                            if z.isDisc { DiscFace(dir: dir, stick: board.doom).directions(doom: board.doom, board) }
                            else { ButtonFace(zone: z, down: down.contains { layout.button($0) == z }).accessibilityElement().accessibilityLabel(z.title)
                                .accessibilityAddTraits(.isButton).accessibilityAction { board.tap(z.bits) } }
                        }
                        .accessibilityIdentifier("pad.\(z.id)")
                        .frame(width: z.rect.width, height: z.rect.height).position(z.rect.center)
                    }
                    TouchSurface { p in
                        fingers = Dictionary(uniqueKeysWithValues: p.map { ($0, layout.moved(fingers[$0], to: $1)) })
                        let mask = layout.mask(Array(fingers.values))
                        if mask & ~board.held != 0 { buzz.impactOccurred() }
                        board.hold(mask)
                    }
                }
            }
        }
        .padding(.horizontal, 14).padding(.vertical, 10)
        .dynamicTypeSize(...DynamicTypeSize.xLarge)
        .foregroundStyle(.white)
        .defersSystemGestures(on: .all).persistentSystemOverlays(.hidden)
        .onAppear { buzz.prepare() }
    }

    private var wide: Bool { vertical == .compact }
    private var bricks: Bool { board.state.game == "bricks" }
    private var sleigh: Bool { board.state.game == "sleigh" }

    @ViewBuilder private var topBar: some View {
        if wide {
            HStack(spacing: 10) { games; Spacer(minLength: 0); middle; Spacer(minLength: 0); tilts }
        } else {
            VStack(spacing: 14) {
                HStack(spacing: 10) { games; Spacer(minLength: 0); tilts }
                middle.frame(maxWidth: .infinity)
            }
        }
    }

    private var games: some View {
        Button { board.state.game == "menu" ? padInMenu = false : board.leave() } label: { chip("Games", "square.grid.2x2.fill") }
            .accessibilityIdentifier("games").accessibilityHint("Leaves this game")
    }

    @ViewBuilder private var tilts: some View {
        if bricks && board.tilt.available {
            if board.tilt.on {
                Button { board.tilt.center() } label: { chip("Center", "scope") }.accessibilityIdentifier("center")
                    .accessibilityHint("Makes the way you hold the phone now the middle")
            }
            Button { board.setTilt(!board.tilt.on) } label: { chip("Tilt", "iphone.gen3.landscape", board.tilt.on) }
                .accessibilityIdentifier("tilt").accessibilityValue(board.tilt.on ? "On" : "Off")
        }
    }

    private func chip(_ t: String, _ icon: String, _ on: Bool = false) -> some View {
        Label(t, systemImage: icon).font(.round(17)).lineLimit(1).fixedSize().padding(.horizontal, 14).frame(height: 48)
            .foregroundStyle(on ? Color.ink : .white).background(on ? Color.mint : .panel, in: .capsule)
    }

    @ViewBuilder private var middle: some View {
        let s = board.state
        VStack(spacing: wide ? 0 : 10) {
            if bricks {
                HStack(spacing: wide ? 14 : 24) { number("Score", s.score); number("Best", s.best); number("Level", s.level); number("Rows", s.lines) }
            }
            if sleigh { HStack(spacing: wide ? 14 : 24) { number("Score", s.score); number("Best", s.best) } }
            if let note { Text(note).font(.round(wide ? 15 : 20)).foregroundStyle(Color.sun).lineLimit(1).minimumScaleFactor(0.7).accessibilityIdentifier("note") }
            else if !bricks && !sleigh { Text(title).font(.round(20)).lineLimit(1).minimumScaleFactor(0.6).accessibilityIdentifier("title") }
        }
    }

    private func number(_ name: String, _ n: Int) -> some View {
        VStack(spacing: 0) {
            Text(name).font(.round(12)).foregroundStyle(.white.opacity(0.75))
            Text(verbatim: "\(n)").font(.round(wide ? 18 : 24, .heavy)).monospacedDigit().lineLimit(1).minimumScaleFactor(0.6)
        }
        .accessibilityElement(children: .combine).accessibilityIdentifier("number.\(name.lowercased())")
    }

    private var title: String {
        switch board.state.game {
        case "doom": "Doom"
        case "menu": "Pick a game, press A"
        default: board.state.rom.isEmpty ? "Your game" : board.state.rom
        }
    }

    private var note: String? {
        if !board.state.err.isEmpty { return board.state.err }
        switch board.state.state {
        case "ready": return "Press A to fly"
        case "pause": return board.doom ? "Paused. Press Menu" : board.state.game == "gb" ? "Paused. Press Start" : "Paused. Press A"   // the same words as on the board
        case "over": return board.state.game == "gb" ? "This game stopped. Tap Games" : "Game over. Press A"
        case "load": return "Starting..."
        default: return nil
        }
    }
}

struct ButtonFace: View {
    let zone: Zone, down: Bool

    private var color: Color {
        switch zone.id {
        case "a": .sun
        case "b", "fire": .coral
        default: .rim
        }
    }

    var body: some View {
        let main = ["a", "b", "fire"].contains(zone.id), shape = RoundedRectangle(cornerRadius: min(zone.rect.height * 0.3, 34))
        ZStack {
            shape.fill(main ? color : .panel)
            shape.strokeBorder(down ? .white : color, lineWidth: down ? 5 : 3)
            if down { shape.fill(.white.opacity(0.25)) }
            Text(zone.title).font(.round(main ? 34 : 19, .heavy)).foregroundStyle(main ? Color.ink : .white)
                .lineLimit(1).minimumScaleFactor(0.6).padding(.horizontal, 6)
        }
        .scaleEffect(down ? 0.95 : 1)
    }
}

/// A round pad with four arrows, or for Doom a stick that leans.
struct DiscFace: View {
    let dir: Dir, stick: Bool

    var body: some View {
        GeometryReader { g in
            let r = g.size.width / 2
            ZStack {
                Circle().fill(Color.panel)
                Circle().strokeBorder(Color.rim, lineWidth: 3)
                ForEach([(Dir.up, 0.0), (.right, 90), (.down, 180), (.left, 270)], id: \.1) { d, angle in
                    Image(systemName: "chevron.up").font(.system(size: r * 0.34, weight: .black))
                        .foregroundStyle(dir.contains(d) ? Color.sun : .white.opacity(0.7))
                        .offset(y: -r * 0.7).rotationEffect(.degrees(angle))
                }
                if stick { Circle().fill(Color.sun).frame(width: r * 0.8).offset(lean(r * 0.35)) }
                else { Circle().fill(Color.backdrop).frame(width: r * 0.5) }
            }
        }
    }

    private func lean(_ d: CGFloat) -> CGSize {
        let x: CGFloat = dir.contains(.left) ? -d : dir.contains(.right) ? d : 0, y: CGFloat = dir.contains(.up) ? -d : dir.contains(.down) ? d : 0
        return x != 0 && y != 0 ? CGSize(width: x * 0.7, height: y * 0.7) : CGSize(width: x, height: y)
    }
}

extension View {
    @MainActor func directions(doom: Bool, _ board: Board) -> some View {
        accessibilityElement().accessibilityLabel(doom ? "Stick" : "Direction pad")
            .accessibilityAction(named: "Up") { board.tap(Dir.up.bits(doom: doom)) }
            .accessibilityAction(named: "Down") { board.tap(Dir.down.bits(doom: doom)) }
            .accessibilityAction(named: "Left") { board.tap(Dir.left.bits(doom: doom)) }
            .accessibilityAction(named: "Right") { board.tap(Dir.right.bits(doom: doom)) }
    }
}

struct TouchSurface: UIViewRepresentable {
    let changed: ([(ObjectIdentifier, CGPoint)]) -> Void

    func makeUIView(context: Context) -> Surface { Surface() }
    func updateUIView(_ v: Surface, context: Context) { v.changed = changed }
    static func dismantleUIView(_ v: Surface, coordinator: ()) { v.changed([]); v.changed = { _ in } }

    final class Surface: UIView {
        var changed: ([(ObjectIdentifier, CGPoint)]) -> Void = { _ in }

        override init(frame: CGRect) { super.init(frame: frame); isMultipleTouchEnabled = true }
        required init?(coder: NSCoder) { fatalError() }

        override func touchesBegan(_ t: Set<UITouch>, with e: UIEvent?) { report(e) }
        override func touchesMoved(_ t: Set<UITouch>, with e: UIEvent?) { report(e) }
        override func touchesEnded(_ t: Set<UITouch>, with e: UIEvent?) { report(e) }
        override func touchesCancelled(_ t: Set<UITouch>, with e: UIEvent?) { report(e) }

        private func report(_ e: UIEvent?) {
            let down = e?.touches(for: self)?.filter { $0.phase != .ended && $0.phase != .cancelled } ?? []
            changed(down.map { (ObjectIdentifier($0), $0.location(in: self)) })
        }
    }
}
