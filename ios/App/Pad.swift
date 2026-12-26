// Where the buttons are, and which bits the fingers on them mean. Pure, so it can be tested.
import CoreGraphics
import Foundation

enum PadBit { static let a: UInt16 = 1, b: UInt16 = 2, select: UInt16 = 4, start: UInt16 = 8,
                         right: UInt16 = 16, left: UInt16 = 32, up: UInt16 = 64, down: UInt16 = 128 }
enum DoomBit { static let use: UInt16 = 1, fire: UInt16 = 2, stepLeft: UInt16 = 4, stepRight: UInt16 = 8, gun: UInt16 = 9,
                          up: UInt16 = 0x10, down: UInt16 = 0x20, left: UInt16 = 0x40, right: UInt16 = 0x80, menu: UInt16 = 0x100, map: UInt16 = 0x200 }

struct Dir: OptionSet, Equatable {
    let rawValue: Int
    static let up = Dir(rawValue: 1), down = Dir(rawValue: 2), left = Dir(rawValue: 4), right = Dir(rawValue: 8)

    /// Straight directions get 60 degrees each, diagonals 30, so a thumb pushing left does not also push up.
    static func from(dx: CGFloat, dy: CGFloat, radius: CGFloat) -> Dir {
        let d = hypot(dx, dy)
        guard d > radius * 0.22 else { return [] }
        var dir: Dir = []
        if dy < -d * 0.5 { dir.insert(.up) }
        if dy > d * 0.5 { dir.insert(.down) }
        if dx < -d * 0.5 { dir.insert(.left) }
        if dx > d * 0.5 { dir.insert(.right) }
        return dir
    }

    func bits(doom: Bool) -> UInt16 {
        var m: UInt16 = 0
        if contains(.up) { m |= doom ? DoomBit.up : PadBit.up }
        if contains(.down) { m |= doom ? DoomBit.down : PadBit.down }
        if contains(.left) { m |= doom ? DoomBit.left : PadBit.left }
        if contains(.right) { m |= doom ? DoomBit.right : PadBit.right }
        return m
    }
}

struct Zone: Identifiable, Equatable {
    let id: String, title: String
    var bits: UInt16 = 0
    var rect: CGRect
    var isDisc = false
}

/// A finger keeps to what it touched first: from the disc it only steers, from a button it only presses buttons.
struct Finger: Equatable {
    var at: CGPoint
    var steers: Bool?                                // nil: has not touched anything yet
}

struct PadLayout {
    let doom: Bool, bricks: Bool
    let zones: [Zone]
    var disc: Zone { zones[0] }

    init(size: CGSize, doom: Bool, bricks: Bool = false) {
        self.doom = doom; self.bricks = bricks
        zones = doom ? Self.doomZones(size) : Self.padZones(size)
    }

    /// Everything the fingers hold right now. Buttons reach 8 points past their edge, the disc half a radius.
    func mask(_ fingers: [Finger]) -> UInt16 {
        let buttons = fingers.map(button)
        var m = buttons.reduce(direction(fingers).bits(doom: doom)) { $0 | ($1?.bits ?? 0) }
        // Open and Step right together would read as Gun, so Open goes first.
        if doom, m & DoomBit.gun == DoomBit.gun, !buttons.contains(where: { $0?.bits == DoomBit.gun }) { m &= ~DoomBit.stepRight }
        return m
    }

    func direction(_ fingers: [Finger]) -> Dir {
        fingers.reduce(into: Dir()) { if $1.steers == true { $0.formUnion(dir(at: $1.at)) } }
    }

    func button(_ f: Finger) -> Zone? { f.steers == false ? button(at: f.at) : nil }

    /// The same finger in a new place; nil for a new finger.
    func moved(_ f: Finger?, to p: CGPoint) -> Finger {
        var f = f ?? Finger(at: p)
        f.at = p
        if f.steers == nil { f.steers = button(at: p) != nil ? false : onDisc(p) ? true : nil }
        return f
    }

    private func button(at p: CGPoint) -> Zone? {
        zones.filter { !$0.isDisc && $0.rect.insetBy(dx: -8, dy: -8).contains(p) }
            .min { $0.rect.center.distance(p) < $1.rect.center.distance(p) }
    }

    private func onDisc(_ p: CGPoint) -> Bool { disc.rect.center.distance(p) < disc.rect.width * 0.75 }

    private func dir(at p: CGPoint) -> Dir {
        guard onDisc(p) else { return [] }
        let c = disc.rect.center
        var d = Dir.from(dx: p.x - c.x, dy: p.y - c.y, radius: disc.rect.width / 2)
        if bricks, d.contains(.left) || d.contains(.right) { d.remove(.up) }     // up drops the piece: never by accident
        return d
    }

    private static func padZones(_ s: CGSize) -> [Zone] {
        let disc: CGRect, b: CGFloat, a: CGPoint, bPos: CGPoint, start: CGRect, select: CGRect
        if s.width > s.height {
            let d = min(s.height * 0.94, s.width * 0.37, 320)
            b = min(s.height * 0.42, s.width * 0.165, 140)
            disc = CGRect(x: 0, y: (s.height - d) / 2, width: d, height: d)
            a = CGPoint(x: s.width - b / 2, y: s.height / 2 - b * 0.55)
            bPos = CGPoint(x: a.x - b * 1.12, y: s.height / 2 + b * 0.55)
            let left = d, right = bPos.x - b / 2, w = min(right - left - 28, 130), x = (left + right) / 2 - w / 2
            start = CGRect(x: x, y: s.height - 68, width: w, height: 60)
            select = CGRect(x: x, y: s.height - 144, width: w, height: 60)
        } else {
            let d = min(s.width * 0.55, s.height * 0.6), low = s.height - 84
            b = min(s.width * 0.23, d * 0.46)
            disc = CGRect(x: 0, y: low - d, width: d, height: d)
            a = CGPoint(x: s.width - b / 2, y: low - d / 2 - b * 0.55)
            bPos = CGPoint(x: a.x - b * 0.85, y: low - d / 2 + b * 0.6)
            let w = (s.width - 16) / 2
            select = CGRect(x: 0, y: s.height - 64, width: w, height: 60)
            start = CGRect(x: w + 16, y: s.height - 64, width: w, height: 60)
        }
        func square(_ c: CGPoint) -> CGRect { CGRect(x: c.x - b / 2, y: c.y - b / 2, width: b, height: b) }
        return [Zone(id: "dpad", title: "", rect: disc, isDisc: true),
                Zone(id: "a", title: "A", bits: PadBit.a, rect: square(a)),
                Zone(id: "b", title: "B", bits: PadBit.b, rect: square(bPos)),
                Zone(id: "select", title: "Select", bits: PadBit.select, rect: select),
                Zone(id: "start", title: "Start", bits: PadBit.start, rect: start)]
    }

    private static func doomZones(_ s: CGSize) -> [Zone] {
        var r: [String: CGRect] = [:]
        let gap: CGFloat = 14, disc: CGRect
        if s.width > s.height {
            let d = min(s.height * 0.94, s.width * 0.36, 320), w = min(s.width * 0.42, 380), x = s.width - w, half = (w - gap) / 2
            let row = (s.height - gap * 2) * 0.28, fire = s.height - gap * 2 - row * 2
            disc = CGRect(x: 0, y: (s.height - d) / 2, width: d, height: d)
            r["open"] = CGRect(x: x, y: 0, width: half, height: row)
            r["gun"] = CGRect(x: x + half + gap, y: 0, width: half, height: row)
            r["fire"] = CGRect(x: x, y: row + gap, width: w, height: fire)
            r["stepLeft"] = CGRect(x: x, y: s.height - row, width: half, height: row)
            r["stepRight"] = CGRect(x: x + half + gap, y: s.height - row, width: half, height: row)
            let mw = min(x - d - 28, 120), mx = (d + x) / 2 - mw / 2
            r["menu"] = CGRect(x: mx, y: 0, width: mw, height: 60)
            r["map"] = CGRect(x: mx, y: 60 + gap, width: mw, height: 60)
        } else {
            let d = min(s.width * 0.55, s.height * 0.5), half = (s.width - gap) / 2
            let row = min((s.height - d - gap * 3) / 3, 84)
            disc = CGRect(x: 0, y: s.height - d, width: d, height: d)
            r["fire"] = CGRect(x: d + gap, y: s.height - d, width: s.width - d - gap, height: d)
            for (i, pair) in [("gun", "open"), ("stepLeft", "stepRight"), ("menu", "map")].enumerated() {
                let y = s.height - d - CGFloat(i + 1) * (row + gap)
                r[pair.0] = CGRect(x: 0, y: y, width: half, height: row)
                r[pair.1] = CGRect(x: half + gap, y: y, width: half, height: row)
            }
        }
        let all: [(String, String, UInt16)] = [("fire", "Fire", DoomBit.fire), ("open", "Open", DoomBit.use), ("gun", "Gun", DoomBit.gun),
            ("stepLeft", "Step left", DoomBit.stepLeft), ("stepRight", "Step right", DoomBit.stepRight), ("menu", "Menu", DoomBit.menu), ("map", "Map", DoomBit.map)]
        return [Zone(id: "stick", title: "", rect: disc, isDisc: true)] + all.map { Zone(id: $0.0, title: $0.1, bits: $0.2, rect: r[$0.0]!) }
    }
}

extension CGRect { var center: CGPoint { CGPoint(x: midX, y: midY) } }
extension CGPoint { func distance(_ p: CGPoint) -> CGFloat { hypot(x - p.x, y - p.y) } }
