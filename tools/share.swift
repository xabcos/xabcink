// Render the public Open Graph card from the same headline, screen and CSS as the homepage.
import Cocoa
import WebKit

@MainActor final class Card: NSObject, WKNavigationDelegate {
    let root = URL(fileURLWithPath: FileManager.default.currentDirectoryPath).appendingPathComponent("pages")
    let view: WKWebView
    let window: NSWindow

    override init() {
        let frame = NSRect(x: 0, y: 0, width: 1200, height: 630)
        let config = WKWebViewConfiguration()
        config.websiteDataStore = .nonPersistent()
        config.userContentController.addUserScript(WKUserScript(source: """
        // Render the static first page, without requesting prices or the interactive reader.
        window.fetch = () => Promise.reject();
        """, injectionTime: .atDocumentStart, forMainFrameOnly: true))
        view = WKWebView(frame: frame, configuration: config)
        window = NSWindow(contentRect: frame, styleMask: .borderless, backing: .buffered, defer: false)
        super.init()
        window.contentView = view
        window.setFrameOrigin(NSPoint(x: -4800, y: -4100))
        window.orderBack(nil)
        view.navigationDelegate = self
        let port = CommandLine.arguments.dropFirst().first.flatMap(UInt16.init) ?? 8200
        view.load(URLRequest(url: URL(string: "http://127.0.0.1:\(port)/")!))
        DispatchQueue.main.asyncAfter(deadline: .now() + 20) { exit(1) }
    }

    func webView(_ webView: WKWebView, didFinish navigation: WKNavigation!) {
        Task {
            do {
                _ = try await view.callAsyncJavaScript("""
                if(document.querySelector('h1')?.textContent!=='XABCInk')throw Error('Check the local Pages server');
                document.documentElement.removeAttribute('data-dark');
                document.querySelectorAll('header,.actions,.note,.caption').forEach(n=>n.style.display='none');
                document.querySelector('.spread').style='min-height:0;height:630px;padding:0';
                document.querySelector('.intro').style='height:630px';
                document.querySelector('.lead').style.paddingBottom='30px';
                await document.fonts.ready;
                await document.querySelector('#screen').decode();
                if(!document.querySelector('.sea svg') || getComputedStyle(document.querySelector('.spread')).display!=='grid')throw Error('Missing homepage assets');
                """, arguments: [:], in: nil, contentWorld: .page)
                let config = WKSnapshotConfiguration()
                config.afterScreenUpdates = false
                config.snapshotWidth = NSNumber(value: 1200 / window.backingScaleFactor)
                let image = try await view.takeSnapshot(configuration: config)
                guard let data = image.tiffRepresentation, let bitmap = NSBitmapImageRep(data: data),
                      bitmap.pixelsWide == 1200, bitmap.pixelsHigh == 630,
                      let jpeg = bitmap.representation(using: .jpeg, properties: [.compressionFactor: 0.93]) else { exit(1) }
                try jpeg.write(to: root.appendingPathComponent("assets/book.jpg"), options: .atomic)
                exit(0)
            } catch { print(error); exit(1) }
        }
    }
}

let app = NSApplication.shared
let card = Card()
app.run()
