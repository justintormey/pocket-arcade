// The two connections to the board: a WebSocket for buttons, and a plain POST for a game file.
// Network.framework, because it can insist on Wi-Fi when the Wi-Fi has no internet.
import Foundation
import Network

struct BoardAddress {
    let host: String, port: UInt16, direct: Bool     // direct: from "-board host:port", no Wi-Fi to join

    static let fromLaunch: BoardAddress = {
        guard let s = UserDefaults.standard.string(forKey: "board") else { return BoardAddress(host: "192.168.4.1", port: 80, direct: false) }
        let p = s.split(separator: ":")
        return BoardAddress(host: String(p.first ?? "localhost"), port: p.count > 1 ? UInt16(p[1]) ?? 80 : 80, direct: true)
    }()

    var parameters: NWParameters {
        let tcp = NWProtocolTCP.Options()
        tcp.noDelay = true
        let p = NWParameters(tls: nil, tcp: tcp)
        if !direct { p.requiredInterfaceType = .wifi }
        return p
    }
}

@MainActor final class Socket {
    var opened: () -> Void = {}, text: (Data) -> Void = { _ in }, closed: () -> Void = {}
    private(set) var ready = false
    private(set) var story = ""                        // the states it went through, for the log
    private let c: NWConnection

    /// iOS blocks the app from the local network until the person allows it.
    var blocked: Bool { c.currentPath?.unsatisfiedReason == .localNetworkDenied }

    init(_ a: BoardAddress, _ p: NWParameters? = nil) {
        let p = p ?? a.parameters, ws = NWProtocolWebSocket.Options()
        ws.autoReplyPing = true
        p.defaultProtocolStack.applicationProtocols.insert(ws, at: 0)
        c = NWConnection(to: .url(URL(string: "ws://\(a.host):\(a.port)/ws")!), using: p)
        c.stateUpdateHandler = { [weak self] s in
            MainActor.assumeIsolated {
                guard let self else { return }
                self.story += "\(s) [\(self.c.currentPath.map { "\($0.status) \($0.unsatisfiedReason)" } ?? "no path")]; "
                switch s {
                case .ready: self.ready = true; self.opened(); self.receive()
                case .failed: self.closed()
                case .waiting where self.blocked || self.c.currentPath?.status == .satisfied: self.closed()
                // else no Wi-Fi address yet: iOS goes on by itself when there is one, and Board gives up after 3 s
                default: break
                }
            }
        }
        c.start(queue: .main)
    }

    func send(_ s: String) {
        let m = NWProtocolWebSocket.Metadata(opcode: .text)
        c.send(content: Data(s.utf8), contentContext: .init(identifier: "text", metadata: [m]), completion: .idempotent)
    }

    func cancel() { opened = {}; text = { _ in }; closed = {}; ready = false; c.cancel() }

    private func receive() {
        c.receiveMessage { [weak self] data, context, _, error in
            MainActor.assumeIsolated {
                guard let self else { return }
                let ws = context?.protocolMetadata(definition: NWProtocolWebSocket.definition) as? NWProtocolWebSocket.Metadata
                if error != nil || ws?.opcode == .close || (ws == nil && data == nil) { self.closed(); return }
                if let data { self.text(data) }
                self.receive()
            }
        }
    }
}

@MainActor final class Upload {
    var progress: (Double) -> Void = { _ in }
    var done: (String?) -> Void = { _ in }           // nil = loaded, else why not
    private let c: NWConnection, body: Data, head: Data
    private var sent = 0, there = 0, reply = Data(), finished = false, movedAt = Date()
    private var watch: Timer?
    private nonisolated static let broke = "The game did not arrive. Please load it again."

    init(_ a: BoardAddress, name: String, body: Data) {
        self.body = body
        head = Data("POST \(Self.path(name)) HTTP/1.1\r\nHost: \(a.host)\r\nContent-Type: application/octet-stream\r\nContent-Length: \(body.count)\r\nConnection: close\r\n\r\n".utf8)
        c = NWConnection(host: .init(a.host), port: .init(rawValue: a.port)!, using: a.parameters)
    }

    /// The board takes 512 bytes at most and shows 16 letters. 32 letters stay below that even at 12 bytes each.
    nonisolated static func path(_ name: String) -> String {
        let short = String(String.UnicodeScalarView(name.unicodeScalars.prefix(32)))
        return "/rom?name=" + (short.addingPercentEncoding(withAllowedCharacters: .alphanumerics.intersection(.init(charactersIn: "\0"..."\u{7f}"))) ?? "game")
    }

    func start() {
        movedAt = Date()
        c.stateUpdateHandler = { [weak self] s in
            MainActor.assumeIsolated {
                switch s {
                case .ready: self?.begin()
                case .failed: self?.finish(Self.broke)
                default: break
                }
            }
        }
        watch = .scheduledTimer(withTimeInterval: 0.2, repeats: true) { [weak self] _ in MainActor.assumeIsolated { self?.look() } }
        c.start(queue: .main)
    }

    func cancel() { finished = true; watch?.invalidate(); c.forceCancel() }

    private func begin() { receive(); c.send(content: head, completion: .contentProcessed { _ in }); next() }

    /// Tells how much has really arrived: what was handed to iOS, less what still waits in its buffer.
    private func look() {
        let waiting = (c.metadata(definition: NWProtocolTCP.definition) as? NWProtocolTCP.Metadata)?.availableSendBuffer ?? 0
        let now = max(there, sent - Int(waiting))
        if now > there { there = now; movedAt = Date(); progress(Double(there) / Double(body.count)) }
        else if Date().timeIntervalSince(movedAt) > 30 { finish(Self.broke) }
    }

    private func next() {
        guard sent < body.count, !finished else { return }
        let part = body.subdata(in: sent..<min(sent + 8192, body.count))
        c.send(content: part, completion: .contentProcessed { [weak self] e in
            MainActor.assumeIsolated {
                guard let self, !self.finished, e == nil else { return }     // the reply says what went wrong
                self.sent += part.count
                self.next()
            }
        })
    }

    private func receive() {
        c.receive(minimumIncompleteLength: 1, maximumLength: 4096) { [weak self] data, _, end, error in
            MainActor.assumeIsolated {
                guard let self, !self.finished else { return }
                self.reply += data ?? Data()
                if let r = Self.parse(self.reply) { self.finish(r.ok ? nil : r.err) }
                else if end || error != nil { self.finish(Self.broke) }
                else { self.receive() }
            }
        }
    }

    /// The answer once its JSON body is all here, else nil.
    nonisolated static func parse(_ reply: Data) -> (ok: Bool, err: String)? {
        guard let gap = reply.range(of: Data("\r\n\r\n".utf8)),
              let j = try? JSONSerialization.jsonObject(with: reply[gap.upperBound...]) as? [String: Any] else { return nil }
        let err = j["err"] as? String ?? ""
        return (j["ok"] as? Bool ?? false, err.isEmpty ? broke : err)
    }

    private func finish(_ problem: String?) { guard !finished else { return }; cancel(); done(problem) }
}
