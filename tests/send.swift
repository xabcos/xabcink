import Cocoa
import Foundation
import WebKit

@MainActor class TransferCheck: NSObject, WKNavigationDelegate {
    let web: WKWebView
    let window: NSWindow
    let base = URL(fileURLWithPath: FileManager.default.currentDirectoryPath)
    let live = CommandLine.arguments.contains("--device")
    let phone = CommandLine.arguments.contains("--phone")
    override init(){
        let frame=NSRect(x:0,y:0,width:phone ? 390:1050,height:phone ? 844:800)
        let config=WKWebViewConfiguration()
        config.websiteDataStore = .nonPersistent()
        if !live {
            config.userContentController.addUserScript(WKUserScript(source:"""
            window.sample=[{id:'demo1',name:'纸上的风.epub',title:'纸上的风',author:'XABC'},
                           {id:'demo2',name:'风中的纸.epub',title:'风中的纸',author:'XABC'}];
            window.fetch=async (url,init)=>{
                if(url==='/books' && init.headers['X-XABC']==='books')return {ok:true,json:async()=>sample.slice()};
                if(url==='/book' && init.method==='DELETE' && init.headers['X-XABC-Confirm']==='test'){
                    sample=sample.filter(b=>b.id!=='test');return {ok:true};
                }
                throw Error('unexpected request');
            };
            window.addEventListener('DOMContentLoaded',()=>refreshBooks());
            """,injectionTime:.atDocumentStart,forMainFrameOnly:true))
        }
        web=WKWebView(frame:frame,configuration:config)
        window=NSWindow(contentRect:frame,styleMask:[.borderless],backing:.buffered,defer:false)
        super.init()
        window.contentView=web
        window.setFrameOrigin(NSPoint(x:-3000,y:-2000))
        window.orderBack(nil)
        web.navigationDelegate=self
        if live {web.load(URLRequest(url:URL(string:"http://192.168.4.1/")!))}
        else {let url=base.appendingPathComponent("main/send.html");web.loadFileURL(url,allowingReadAccessTo:url)}
    }
    func webView(_ webView: WKWebView,didFailProvisionalNavigation nav: WKNavigation!,withError err:Error) {
        print("Page unavailable",(err as NSError).code);exit(1)
    }
    func webView(_ webView:WKWebView,didFinish navigation: WKNavigation!) {
        DispatchQueue.main.asyncAfter(deadline:.now()+0.35){[self] in
            web.takeSnapshot(with:nil){ [self] image,_ in
                guard let tiff=image?.tiffRepresentation, let png=NSBitmapImageRep(data:tiff)?.representation(using:.png,properties:[:]) else {exit(2)}
                if !live {try! png.write(to:base.appendingPathComponent(phone ? "out/phone.png":"out/drop.png"))}
                let epub=try! Data(contentsOf:base.appendingPathComponent("out/probe.epub")).base64EncodedString()
                let title=try! String(contentsOf:base.appendingPathComponent("out/probe.name"),encoding:.utf8)
                let mock=live ? "" : """
                window.XMLHttpRequest=class {
                   constructor(){this.upload={};this.headers={}}
                   open(method,url){if(method!=='PUT'||url!=='/book')throw Error('URL')}
                   setRequestHeader(k,v){this.headers[k]=v}
                   send(file){
                     if(file.size===134217729){
                       if(this.timeout)throw Error('fixed upload timer');
                       this.status=201;this.responseText='large accepted';this.onloadend();return;
                     }
                     if(decodeURIComponent(this.headers['X-Book-Name'])!==title||file.size!==raw.length||this.headers['Content-Type']!=='application/epub+zip')throw Error('wire format');
                     sample.push({id:'test',name:title,title:'纸上的风',author:'<i>XABC</i>'});
                     this.status=201;this.responseText='已加入书架';this.onloadend();
                   }
                };
                """
                self.web.callAsyncJavaScript("""
                if(document.documentElement.scrollWidth>innerWidth)throw Error('width');
                \(mock)
                const untilReady=async()=>{for(let i=0;i<150&&loading;i++)await new Promise(r=>setTimeout(r,40));if(loading)throw Error('timeout')};
                await untilReady();
                const expected=liveTest ? 0:2;
                const check=n=>{if(books.children.length!==n||byId('count').textContent!==n+' 本')throw Error('unexpected device shelf')};
                check(expected);
                const raw=Uint8Array.from(atob(encoded),x=>x.charCodeAt(0));
                const file=new File([raw],title,{type:'application/epub+zip'});
                const data=new DataTransfer();
                data.items.add(file);
                data.items.add(new File(['wrong'],'<b>.txt'));
                window.dispatchEvent(new DragEvent('drop',{dataTransfer:data,cancelable:true}));
                await queue;
                const rows=document.querySelectorAll('#list li');
                if(rows.length!==2||rows[0].querySelector('b')||rows[0].className!=='error')throw Error('list');
                const success=rows[1].querySelector('i').textContent;
                if(!liveTest)enqueue([{name:"large.epub",size:134217729}]);
                enqueue([{name:"书".repeat(130)+".epub",size:4096}]);
                await queue;
                const hints=Array.from(document.querySelectorAll("#list li i"),x=>x.textContent);
                if(hints[0]!=="请缩短文件名"||(!liveTest&&hints[1]!=="large accepted")||pending!==0)
                    throw Error("client size/name validation");
                await untilReady();
                if(success!=='已加入书架')throw Error('upload failed');
                check(expected+1);
                if(books.querySelector('i')||document.documentElement.scrollWidth>innerWidth)throw Error('unsafe or overflowing filename');
                const target=Array.from(books.children).find(li=>li.querySelector('span').textContent.endsWith(' · '+title));
                if(!target||target.querySelector('b').textContent!=='纸上的风')throw Error('test book missing');
                const button=target.querySelector('button');
                button.click();
                if(!dialog.open||byId('filename').textContent!==title||byId('chosen').textContent!=='纸上的风')throw Error('confirmation');
                byId('cancel').click();
                if(dialog.open)throw Error('cancel');
                check(expected+1);
                button.click();
                if(!dialog.open||byId('filename').textContent!==title)throw Error('selection');
                await byId('erase').onclick();
                await untilReady();
                if(dialog.open||message.textContent!=='已删除《纸上的风》')throw Error('delete failed');
                check(expected);
                return success;
                """,arguments:["encoded":epub,"title":title,"liveTest":live],in:nil,in:.page){result in
                    switch result {
                    case .success(let status):
                        print("WebKit upload, cancel and delete OK",status as? String ?? "no response")
                        exit(status as? String=="已加入书架" ? 0:3)
                    case .failure(let err):
                        print("WebKit failed",(err as NSError).code, (err as NSError).userInfo["WKJavaScriptExceptionMessage"] ?? "")
                        exit(4)
                    }
                }
            }
        }
    }
}
let app=NSApplication.shared
app.setActivationPolicy(.prohibited)
let transferCheck=MainActor.assumeIsolated { TransferCheck() }
DispatchQueue.main.asyncAfter(deadline:.now()+45){exit(5)}
app.run()
