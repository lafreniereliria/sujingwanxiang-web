import AppKit
import Foundation

final class PetMenu: NSObject, NSApplicationDelegate {
    let item = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
    let menu = NSMenu()
    let version = NSMenuItem(), connection = NSMenuItem(), status = NSMenuItem()
    let login = NSMenuItem()
    let root = Bundle.main.bundleURL.deletingLastPathComponent().deletingLastPathComponent()
    let label = "local.agentpet.menu"
    var child: Process?
    var inFlight = false
    var lastStart = Date.distantPast
    var startup: URL {
        FileManager.default.homeDirectoryForCurrentUser
            .appendingPathComponent("Library/LaunchAgents/\(label).plist")
    }
    let base = "http://127.0.0.1:8765"
    func add(_ title: String, _ action: Selector, _ entry: NSMenuItem = NSMenuItem()) {
        entry.title = title
        entry.target = self
        entry.action = action
        menu.addItem(entry)
    }
    func applicationDidFinishLaunching(_ notification: Notification) {
        item.button?.image = NSImage(systemSymbolName: "pawprint.fill", accessibilityDescription: "AgentPet")
        item.button?.imagePosition = .imageLeading
        item.button?.title = " …"
        item.button?.toolTip = "AgentPet"
        version.title = "AgentPet 3.5.1"
        connection.title = "检查桌宠连接中"
        status.title = "正在连接 Bridge"
        [version, connection, status].forEach { menu.addItem($0) }
        menu.addItem(.separator())
        add("音乐播放…", #selector(music))
        add("Wi-Fi 设置…", #selector(network))
        add("模拟器…", #selector(preview))
        menu.addItem(.separator())
        add("登录时启动桌宠", #selector(toggleLogin), login)
        login.state = FileManager.default.fileExists(atPath: startup.path) ? .on : .off
        add("立即检查连接", #selector(refresh))
        add("退出 AgentPet", #selector(quit))
        item.menu = menu
        refresh()
        let timer = Timer(timeInterval: 3, target: self, selector: #selector(refresh), userInfo: nil, repeats: true)
        RunLoop.main.add(timer, forMode: .common)
    }
    func startBridge() {
        guard child?.isRunning != true, Date().timeIntervalSince(lastStart) > 12 else {return}
        lastStart = Date()
        let p = Process()
        p.executableURL = root.appendingPathComponent(".pio-venv/bin/python")
        p.arguments = ["-B", root.appendingPathComponent("bridge/daemon.py").path]
        p.currentDirectoryURL = root
        var env = ProcessInfo.processInfo.environment
        env["PATH"] = NSHomeDirectory()+"/.local/bin:/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin"
        env["AGENTPET_HOST"] = "127.0.0.1"
        env["AGENTPET_PORT"] = "8765"
        p.environment = env
        p.standardOutput = FileHandle.nullDevice
        p.standardError = FileHandle.nullDevice
        do {try p.run(); child = p; status.title = "正在启动 Bridge"}
        catch {status.title = "未能启动，请检查工程目录和 Python 环境"}
    }
    @objc func refresh() {
        guard !inFlight else {return}
        inFlight = true
        let req = URLRequest(url: URL(string: base+"/api/health")!, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 1.5)
        URLSession.shared.dataTask(with: req) { bytes, _, err in
            DispatchQueue.main.async {
                self.inFlight = false
                guard let data = bytes, let obj = try? JSONSerialization.jsonObject(with:data) as? [String:Any],
                      let link = obj["serial"] as? [String:Any] else {
                    self.item.button?.title = " 离线"
                    self.connection.title = "无法连接本机 Bridge"
                    self.status.title = err == nil ? "本机端口 8765 已占用" : "检查本机服务中"
                    if err != nil {self.startBridge()}
                    return
                }
                let ack = link["last_rx_ack"] as? [String:Any]
                let age = (link["ack_age_ms"] as? Int) ?? Int.max
                let online = age < 3500 && link["connected"] as? Bool == true
                let route = online ? ((link["transport"] as? String) == "wifi" ? "Wi-Fi" : "USB") : "离线"
                self.item.button?.title = " "+route
                self.version.title = "AgentPet  ·  固件 \(online ? (ack?["fw"] as? String ?? "旧版") : "--")    Bridge \(obj["version"] as? String ?? "--")"
                self.connection.title = online ? "\(route) 同步    \(age) ms 前收到回执" : "等待桌宠连接"
                let reasons = ["no_ap":"未找到已存网络","auth":"Wi-Fi 认证未成功","joining":"Wi-Fi 正在入网","online":"Wi-Fi 已同步","subnet":"与 Mac 不同网段",
                               "offline":"Wi-Fi 未配对","unreachable":"Wi-Fi 连接超时","discover":"Wi-Fi 等待 Mac"]
                let network = reasons[ack?["route"] as? String ?? ""] ?? "Wi-Fi 等待同步"
                self.status.title = online ? "\(network)    刷新 \(ack?["flush_ms"] as? Int ?? 0) ms" : "请检查 USB 或同网段 Wi-Fi"
            }
        }.resume()
    }
    @objc func toggleLogin() {
        let fm = FileManager.default
        let args = ["/usr/bin/open", "-gj", Bundle.main.bundleURL.path]
        do {
            if fm.fileExists(atPath: startup.path) {
                let existing = try Data(contentsOf: startup)
                let obj = try PropertyListSerialization.propertyList(from:existing, format:nil) as? [String:Any]
                guard obj?["Label"] as? String == label, obj?["ProgramArguments"] as? [String] == args
                    else { throw CocoaError(.fileWriteFileExists) }
                try fm.removeItem(at: startup)
            } else {
                let config: [String:Any] = ["Label":label,"ProgramArguments":args,"RunAtLoad":true]
                let data = try PropertyListSerialization.data(fromPropertyList:config, format:.xml, options:0)
                try fm.createDirectory(at:startup.deletingLastPathComponent(), withIntermediateDirectories:true)
                try data.write(to:startup, options:.withoutOverwriting)
            }
        } catch {
            let alert = NSAlert(error:error)
            alert.messageText = "无法修改桌宠登录项"
            alert.runModal()
        }
        login.state = fm.fileExists(atPath: startup.path) ? .on : .off
    }
    @objc func music() { NSWorkspace.shared.open(URL(string: base+"/music")!) }
    @objc func network() { NSWorkspace.shared.open(URL(string: base+"/wifi")!) }
    @objc func preview() { NSWorkspace.shared.open(URL(string: base+"/index.html")!) }
    @objc func quit() { NSApp.terminate(nil) }
    func applicationWillTerminate(_ notification: Notification) {
        if child?.isRunning == true {child?.terminate()}
    }
}
let app = NSApplication.shared
let menu = PetMenu()
app.setActivationPolicy(.accessory)
app.delegate = menu
app.run()
