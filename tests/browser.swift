import Cocoa
import WebKit
import Foundation

@MainActor class Preview: NSObject, WKNavigationDelegate {
    let web: WKWebView
    let window: NSWindow
    let base=URL(fileURLWithPath: FileManager.default.currentDirectoryPath)
    let privateBook=CommandLine.arguments.contains("private")
    var tries=0
    var reloading=false
    override init(){
        let box=NSRect(x:0,y:0,width:1260,height:920)
        let settings=WKWebViewConfiguration()
        settings.websiteDataStore = .nonPersistent()
        web=WKWebView(frame:box,configuration:settings)
        window=NSWindow(contentRect:box,styleMask:[.borderless],backing:.buffered,defer:false)
        super.init()
        window.contentView=web
        window.setFrameOrigin(NSPoint(x:-3000,y:-2000))
        window.orderBack(nil)
        web.navigationDelegate=self
        let url=base.appendingPathComponent(privateBook ? "out/我的书架.html":"out/xabcink.html")
        web.loadFileURL(url,allowingReadAccessTo:url)
    }
    func webView(_ webView: WKWebView, didFinish navigation: WKNavigation!) {waitForReady()}
    func waitForReady(){
        web.evaluateJavaScript("document.body.dataset.view||document.getElementById('notice').textContent"){[self] val,err in
            if let err=err{print(err);exit(1)}
            guard let view=val as? String,view.count>0 else {
                tries+=1;if tries>60{print("time out");exit(1)}
                DispatchQueue.main.asyncAfter(deadline:.now()+0.15){self.waitForReady()};return
            }
            if reloading {
                guard view=="1" else {print("restore failed \(view)");exit(2)}
                run("if(reader.value(4)!==1||!reader.value(7)||reader.value(16)!==0||document.body.dataset.footer!=='hidden')throw Error('page, bookmark or full-screen'); act(0,200,773); if(!reader.value(16))throw Error('restore toggle'); 'resume and full-screen OK'"){ self.tryRemoval() }
            }else {
                guard view=="0" else{print(view);exit(1)}
                if privateBook {self.simulate()}else {self.snapshot("preview"){self.simulate()}}
            }
        }
    }
    func run(_ js:String,done:@escaping ()->Void){
        web.evaluateJavaScript(js){val,err in
            if let err=err{print(err);exit(1)}
            print(val ?? "OK");done()
        }
    }
    func tryRemoval(){
        web.callAsyncJavaScript("""
            function check(view,count) {
                if(reader.value(0)!==view||reader.value(8)!==count)throw Error('unexpected deletion state '+reader.value(0)+' / '+reader.value(8));
            }
            act(4);check(0,3);
            const r=paper.getBoundingClientRect(),init={isPrimary:true,button:0,clientX:r.x+r.width/2,clientY:r.y+r.height*.7,pointerId:1};
            paper.dispatchEvent(new PointerEvent('pointerdown',init));
            await new Promise(resolve=>setTimeout(resolve,1150));
            paper.dispatchEvent(new PointerEvent('pointerup',init));
            check(6,3);act(0,130,590);check(7,3);act(0,130,695);check(0,3);
            const stored=localStorage.getItem(reader.key);
            for(let n=3;n>0;n--){
                act(7,220,202);check(6,n);
                act(0,200,590);check(7,n);
                act(0,350,715);check(0,n-1);
            }
            if(localStorage.getItem(reader.key)!==stored)throw Error('persisted preview deletion');
            act(0,420,30);check(5,0);act(4);check(0,0);
            return true;
            """,arguments:[:],in:nil,in:.page){result in
                switch result {
                case .success: print("WebKit long press, cancel, remove to empty, local state intact");exit(0)
                case .failure(let err): print((err as NSError).userInfo["WKJavaScriptExceptionMessage"] ?? "preview failed");exit(6)
                }
            }
    }
    func simulate(){
        run("""
        function expect(q,v){ if(reader.value(q)!==v) throw Error('key '+q+' was '+reader.value(q)+' expected '+v) }
        const key=k=>window.dispatchEvent(new KeyboardEvent('keydown',{key:k,bubbles:true}));
        const clickAt=(x,y)=>{
            let r=paper.getBoundingClientRect();
            const init={isPrimary:true,button:0,clientX:r.x+r.width*x/480,clientY:r.y+r.height*y/800,pointerId:1};
            for(let k of ['pointerdown','pointerup'])paper.dispatchEvent(new PointerEvent(k,init))
        };
        expect(0,0);expect(8,3);
        if(el('stage').querySelectorAll('button').length!==1||el('stage').querySelector('svg'))throw Error('shell');
        el('power').click();expect(0,4);el('power').click();expect(0,0);
        clickAt(404,44);expect(0,5);clickAt(250,764);expect(0,0);
        clickAt(240,211);expect(0,1);expect(4,0);
        expect(16,1);clickAt(17,766);expect(16,0);expect(0,1);expect(4,0);
        clickAt(459,781);expect(16,1);expect(0,1);expect(4,0);
        key('ArrowRight');expect(4,1);
        clickAt(440,25);expect(7,1);
        clickAt(235,415);expect(0,2);
        clickAt(412,576);expect(6,4);
        clickAt(240,307);clickAt(342,577);expect(6,3);
        clickAt(240,307);clickAt(272,577);expect(6,2);
        clickAt(240,307);clickAt(150,577);expect(6,0);
        clickAt(240,307);clickAt(202,577);expect(6,1);expect(4,1);
        key('Enter');expect(0,2);
        clickAt(170,700);expect(0,3);
        clickAt(112,132);expect(0,1);expect(7,1);
        key('s');expect(0,4);key('s');expect(0,1);expect(4,1);
        key('Escape');expect(0,0);
        clickAt(190,545);expect(1,1);
        key('Escape');key('ArrowLeft');key('Enter');expect(1,0);expect(7,1);
        const stickyOffset=reader.value(3);clickAt(241,763);expect(16,0);expect(0,1);expect(3,stickyOffset);expect(7,1);
        key('?');if(!el('tips').open)throw Error('help');el('tips').close();
        if(!el('notice').hidden)throw Error(el('notice').textContent);
        if(!reader.key.startsWith('xabcink.4.')||!localStorage.getItem(reader.key))throw Error('new preview key');
        localStorage.setItem(reader.key.replace('xabcink','xabcbook'),localStorage.getItem(reader.key));
        localStorage.removeItem(reader.key);
        'WebKit interaction OK'
        """){[self] in
            reloading=true;tries=0;web.reload()
        }
    }
    func snapshot(_ name:String,done:@escaping ()->Void) {
        DispatchQueue.main.asyncAfter(deadline:.now()+0.25){[self] in
            let config=WKSnapshotConfiguration()
            config.snapshotWidth=1260
            web.takeSnapshot(with:config){[self] image,error in
                guard let tiff=image?.tiffRepresentation,let bytes=NSBitmapImageRep(data:tiff)?.representation(using:.png,properties:[:]) else{print("no image");exit(1)}
                try! bytes.write(to:base.appendingPathComponent("out/\(name).png"));done()
            }
        }
    }
}
let app=NSApplication.shared
app.setActivationPolicy(.prohibited)
let preview=MainActor.assumeIsolated { Preview() }
DispatchQueue.main.asyncAfter(deadline:.now()+30){exit(3)}
app.run()
