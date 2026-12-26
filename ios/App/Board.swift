// Everything the app knows about the board: joining its Wi-Fi, staying connected, sending buttons.
import NetworkExtension
import Observation
import UIKit

struct BoardState: Equatable {
    var game = "menu", state = "menu", rom = "", err = ""
    var score = 0, best = 0, level = 1, lines = 0, romMax = GameFile.maxSize

    init() {}
    init?(_ json: Data) {
        guard let j = try? JSONSerialization.jsonObject(with: json) as? [String: Any], let g = j["game"] as? String else { return nil }
        func n(_ k: String, _ d: Int) -> Int { j[k] as? Int ?? d }
        game = g; state = j["state"] as? String ?? "play"
        rom = j["rom"] as? String ?? ""; err = j["err"] as? String ?? ""
        score = n("score", 0); best = n("best", 0); level = n("level", 1); lines = n("lines", 0); romMax = n("romMax", GameFile.maxSize)
    }
}

/// Asks iOS for a few more seconds after the app leaves the screen.
@MainActor final class ExtraTime {
    private var id = UIBackgroundTaskIdentifier.invalid
    init() { id = UIApplication.shared.beginBackgroundTask { self.end() } }
    func end() { UIApplication.shared.endBackgroundTask(id); id = .invalid }
}

/// What happened while connecting, in Caches/connection.log: from this start of the app only.
enum ConnectionLog {
    static let file = URL.cachesDirectory.appending(path: "connection.log")
    private static let queue = DispatchQueue(label: "log"), start = Date()
    private static let out: FileHandle? = {
        FileManager.default.createFile(atPath: file.path, contents: nil)
        return try? FileHandle(forWritingTo: file)
    }()
    static func add(_ s: String) {
        let line = String(format: "%7.1f ", Date().timeIntervalSince(start)) + s + "\n"
        queue.async { if let out, (try? out.offset()) ?? 0 < 200_000 { try? out.write(contentsOf: Data(line.utf8)) } }
    }
}

@MainActor @Observable final class Board {
    enum Link { case looking, declined, notFound, noAnswer, blocked, connected }

    private(set) var link = Link.looking {
        didSet {
            UIApplication.shared.isIdleTimerDisabled = link == .connected
            if link != oldValue { ConnectionLog.add("screen: \(link)") }
        }
    }
    private(set) var state = BoardState()
    private(set) var wasConnected = false
    private(set) var held: UInt16 = 0
    private(set) var starting: String?               // the game just asked for
    private(set) var loading: Double?                // 0...1 while a game file is on its way
    var problem: String?                             // a load that did not work, for an alert
    let tilt = Tilt()

    @ObservationIgnored private let address: BoardAddress
    @ObservationIgnored private var socket: Socket?
    @ObservationIgnored private var upload: Upload?
    @ObservationIgnored private var clock: Timer?
    @ObservationIgnored private var triedAt = Date.distantPast
    @ObservationIgnored private var heardAt = Date()
    @ObservationIgnored private var sentAt = Date()
    @ObservationIgnored private var tiltAt = Date()
    @ObservationIgnored private var startingAt = Date()
    @ObservationIgnored private var fails = 0
    @ObservationIgnored private var joinsLeft = 2
    @ObservationIgnored private var joining = false
    @ObservationIgnored private var joinId = 0
    @ObservationIgnored private var joinedAt = Date()
    @ObservationIgnored private let askToJoin: (@escaping @Sendable (Error?) -> Void) -> Void
    @ObservationIgnored private let nearby: () -> Bool
    @ObservationIgnored private let joinLimit: TimeInterval
    @ObservationIgnored private var declined = false
    @ObservationIgnored private var lastTilt = 0
    @ObservationIgnored private var after: String?   // sent as soon as the board is back

    var doom: Bool { state.game == "doom" }

    /// Everything but the defaults is for tests.
    init(address: BoardAddress = .fromLaunch, joinLimit: TimeInterval = 20, nearby: @escaping () -> Bool = Board.onBoardWifi,
         askToJoin: @escaping (@escaping @Sendable (Error?) -> Void) -> Void = Board.askToJoin) {
        self.address = address; self.joinLimit = joinLimit; self.nearby = nearby; self.askToJoin = askToJoin
        tilt.changed = { [weak self] in self?.sendTilt($0) }
    }

    // ---------- Staying connected ----------
    func wake() {
        tilt.resume()
        guard clock == nil else { return }
        fails = 0; joinsLeft = 2; link = .looking; triedAt = .distantPast
        let c = Timer(timeInterval: 0.2, repeats: true) { [weak self] _ in MainActor.assumeIsolated { self?.tick() } }
        RunLoop.main.add(c, forMode: .common)        // .common: also while a list is scrolling
        clock = c
        if !near { join() }
    }

    func sleep() {                                   // going to the background: let go, pause, hang up
        release()
        if tilt.on { send("tx") }
        tilt.rest()
        if state.game != "menu" { send("p") }
        clock?.invalidate(); clock = nil
        let old = socket
        socket = nil; link = .looking
        let extra = ExtraTime()
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.4) { old?.cancel(); extra.end() }
    }

    func tryAgain() { fails = 0; joinsLeft = 2; declined = false; link = .looking; join() }

    private func tick() {
        let now = Date()
        if starting != nil, now.timeIntervalSince(startingAt) > 12 { starting = nil }
        guard let s = socket else {
            if joining, now.timeIntervalSince(joinedAt) > joinLimit {     // iOS may never answer: go on without it, and don't ask twice
                ConnectionLog.add("join: no answer from iOS")
                joining = false; joinsLeft = 0
            }
            if now.timeIntervalSince(triedAt) > 1, !joining || near { connect() }
            return
        }
        if !s.ready { if now.timeIntervalSince(triedAt) > 3 { lost() } }
        else if now.timeIntervalSince(heardAt) > (loading == nil ? 3 : 20) { lost() }
        else if now.timeIntervalSince(sentAt) > 0.35 { sendPad() }          // heartbeat
    }

    private func connect() {
        triedAt = Date()
        ConnectionLog.add("connect: near \(near), \(Self.wifiAddress() ?? "no Wi-Fi address")")
        let s = Socket(address)
        socket = s
        s.opened = { [weak self] in
            guard let self else { return }
            heardAt = Date()
            send("?")
        }
        s.text = { [weak self] in self?.heard($0) }
        s.closed = { [weak self] in self?.lost() }
    }

    private func heard(_ json: Data) {
        guard let new = BoardState(json) else { return }
        heardAt = Date()
        if new.game != state.game { release() }
        if new.game != "menu" || !new.err.isEmpty { starting = nil }
        if new.game != "bricks", tilt.on { setTilt(false) }
        if new != state { state = new }
        if link != .connected { link = .connected; wasConnected = true; fails = 0; joinsLeft = 2; declined = false }
        if let a = after { after = nil; send(a) }
    }

    private func lost() {
        let blocked = socket?.blocked == true
        ConnectionLog.add("lost: blocked \(blocked), \(socket?.story ?? "-")")
        socket?.cancel(); socket = nil
        held = 0
        triedAt = Date()
        fails += 1
        if link == .connected { link = .looking }
        if blocked { link = .blocked; return }
        let near = near
        if !address.direct, !declined, !joining, joinsLeft > 0, Self.shouldJoin(near: near, fails: fails) { join(); return }
        if !near {
            if fails > 1 { link = declined ? .declined : .notFound }
        } else if fails > 2 { link = declined ? .declined : .noAnswer }
    }

    /// A home network can use the board's addresses too: no answer there twice, and it is time to join.
    nonisolated static func shouldJoin(near: Bool, fails: Int) -> Bool { !near || fails > 1 }

    private func join() {
        guard !address.direct, !joining else { return }
        joining = true; joinsLeft -= 1; joinedAt = Date(); joinId += 1
        let id = joinId
        ConnectionLog.add("join: asking iOS")
        askToJoin { error in
            Task { @MainActor in
                ConnectionLog.add("join: iOS says \(error.map { "\(($0 as NSError).domain) \(($0 as NSError).code)" } ?? "ok")")
                if id == self.joinId { self.joining = false; self.triedAt = .distantPast }
                if (error as NSError?)?.code == NEHotspotConfigurationError.userDenied.rawValue { self.declined = true; self.joinsLeft = 0; self.link = .declined }
            }
        }
    }

    nonisolated static func askToJoin(_ done: @escaping @Sendable (Error?) -> Void) {
        let c = NEHotspotConfiguration(ssid: "PocketArcade")
        c.joinOnce = false                           // iOS then asks only the first time
        NEHotspotConfigurationManager.shared.apply(c, completionHandler: done)
    }

    private var near: Bool { address.direct || nearby() }

    /// True when the phone has an address like the board gives out (192.168.4.x) on Wi-Fi.
    nonisolated static func onBoardWifi() -> Bool { wifiAddress()?.hasPrefix("192.168.4.") == true }

    nonisolated static func wifiAddress() -> String? {
        var list: UnsafeMutablePointer<ifaddrs>?
        guard getifaddrs(&list) == 0 else { return nil }
        defer { freeifaddrs(list) }
        for i in sequence(first: list, next: { $0?.pointee.ifa_next }) {
            guard let i = i?.pointee, let a = i.ifa_addr, a.pointee.sa_family == UInt8(AF_INET), String(cString: i.ifa_name) == "en0" else { continue }
            let ip = a.withMemoryRebound(to: sockaddr_in.self, capacity: 1) { UInt32(bigEndian: $0.pointee.sin_addr.s_addr) }
            return [24, 16, 8, 0].map { String(ip >> $0 & 255) }.joined(separator: ".")
        }
        return nil
    }

    // ---------- Playing ----------
    func hold(_ bits: UInt16) {
        guard bits != held, link == .connected else { return }
        held = bits
        sendPad()
    }

    func release() { hold(0) }

    func tap(_ bits: UInt16) {                       // one short press, for VoiceOver
        hold(bits)
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.12) { self.release() }
    }

    func play(_ game: String) { starting = game; startingAt = Date(); send("g" + game) }
    func leave() { release(); send("gmenu") }

    func setTilt(_ on: Bool) { tilt.set(on); if !on { send("tx") } }

    private func sendTilt(_ v: Int) {
        let now = Date()
        guard state.game == "bricks", v != lastTilt || now.timeIntervalSince(tiltAt) > 0.3 else { return }
        lastTilt = v; tiltAt = now
        send("t\(v)", beat: false)
    }

    private func sendPad() { send((doom ? "m" : "b") + String(held, radix: 16)) }

    private func send(_ s: String, beat: Bool = true) {
        guard let k = socket, k.ready else { return }
        if beat { sentAt = Date() }                  // tilt gets no answer, so it can't stand in for the heartbeat
        k.send(s)
    }

    // ---------- Loading a game ----------
    func load(_ picked: Result<URL, Error>) {
        guard case .success(let url) = picked, loading == nil else { return }
        let limit = state.romMax
        loading = 0
        Task {
            do {
                let data = try await Task.detached { () -> Data in
                    let d = try GameFile.read(url, limit: limit)
                    try GameFile.check(d, limit: limit)
                    return d
                }.value
                guard loading != nil else { return }
                send(url.deletingPathExtension().lastPathComponent, data)
            } catch { loading = nil; problem = (error as? GameFile.Problem)?.text ?? "This file could not be opened." }
        }
    }

    private func send(_ name: String, _ data: Data) {
        let u = Upload(address, name: name, body: data)
        let extra = ExtraTime()                      // finish even if the phone is put away
        u.progress = { [weak self] in self?.loading = $0 }
        u.done = { [weak self] why in
            extra.end()
            guard let self else { return }
            loading = nil; upload = nil; heardAt = Date()
            if let why { problem = why; return }
            if socket?.ready == true { play("gb") } else { after = "ggb" }
        }
        upload = u
        u.start()
    }

    func stopLoading() {
        let begun = upload != nil
        upload?.cancel(); upload = nil; loading = nil; heardAt = Date()
        if begun { problem = "Loading stopped. Pick a game to load it again." }
    }
}
