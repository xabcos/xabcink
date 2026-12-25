// Start a loopback server for pages/ first. Each run uses an isolated WebKit data store.
import Cocoa
import WebKit

@MainActor final class HomeTest: NSObject, WKNavigationDelegate {
    let web: WKWebView
    let window: NSWindow
    let args = CommandLine.arguments
    var pass = 0

    override init() {
        let port = UInt16(args[1])!
        let frame = NSRect(x: 0, y: 0, width: Double(args[2])!, height: Double(args[3])!)
        let config = WKWebViewConfiguration()
        config.websiteDataStore = .nonPersistent()
        if #available(macOS 14.0, *) { config.preferences.inactiveSchedulingPolicy = .none }
        // Keep tests offline. Hold the initial book request until after the first tap.
        config.userContentController.addUserScript(WKUserScript(source: """
        window.faults = [];
        if (innerWidth===375)window.DecompressionStream=undefined;
        addEventListener('error', e => faults.push(e.message));
        addEventListener('unhandledrejection', e => faults.push(String(e.reason)));
        const nativeFetch = window.fetch;
        let release;
        const wait = new Promise(r => { release = r });
        let bookRequests = 0, fullRequests = 0;
        window.fetch = async (url,options) => {
          if (url === 'https://store.xabclabs.com/api/products/xabcink') {
            if (options.credentials !== 'omit') throw Error('credentials');
            return Response.json({mode:'production',product:{
              sku:'xabcink',kind:'file',availability:'available',sale_mode:'store_checkout',max_qty:1,fen:200
            }});
          }
          if (url.startsWith('/assets/shelf.gz')) {
            bookRequests++;
            await wait;
            if (sessionStorage.failOnce) {
              sessionStorage.removeItem('failOnce');
              return new Response(null,{status:503});
            }
          }
          if (url.startsWith('/assets/collection.gz')) {
            fullRequests++;
            if (sessionStorage.holdRestore) await wait;
            if (sessionStorage.breakFull) {
              sessionStorage.removeItem('breakFull');
              await new Promise(r=>setTimeout(r,60));
              return new Response(null,{status:503});
            }
          }
          return nativeFetch(url,options);
        };
        """, injectionTime: .atDocumentStart, forMainFrameOnly: true))
        web = WKWebView(frame: frame, configuration: config)
        window = NSWindow(contentRect: frame, styleMask: .borderless, backing: .buffered, defer: false)
        super.init()
        window.contentView = web
        window.setFrameOrigin(NSPoint(x: -4200, y: -4200))
        window.orderBack(nil)
        web.navigationDelegate = self
        web.load(URLRequest(url: URL(string: "http://127.0.0.1:\(port)/")!))
    }

    func webView(_ webView: WKWebView, didFinish navigation: WKNavigation!) {
        let script = """
        const id=name=>document.getElementById(name), screen=id('paper'), button=id('power');
        const check=(ok,msg)=>{if(!ok)throw Error(msg)};
        const pause=()=>new Promise(r=>setTimeout(r,20));
        const until=async f=>{for(let i=0;i<100&&!f();i++)await pause();check(f(),'timed out: '+f)};
        const label=()=>screen.getAttribute('aria-label');
        const view=n=>document.body.dataset.view===String(n);
        function tap(x,y,dx=0,dy=0,cancel=false){
          const r=screen.getBoundingClientRect();
          const send=(type,x,y)=>screen.dispatchEvent(new PointerEvent(type,{
            isPrimary:true,button:0,pointerId:1,pointerType:'touch',
            clientX:r.left+x/480*r.width,clientY:r.top+y/800*r.height
          }));
          send('pointerdown',x,y);
          if(dx||dy)send('pointermove',x+dx,y+dy);
          send(cancel?'pointercancel':'pointerup',x+dx,y+dy);
        }
        const second=()=>view(1)&&label().includes('第 2 页');
        if (pass===3) {
          release();
          scrollTo(0,0);
          id('books').click();await until(()=>view(0));
          if(innerWidth<=740&&innerHeight>=568){
            await until(()=>screen.getBoundingClientRect().bottom<=innerHeight);
            check(id('books').getBoundingClientRect().top>=0,'shelf controls off screen');
          }
          sessionStorage.breakFull='1';
          reader.act(7,215,690);
          await until(()=>id('hint').textContent.includes('重试'));
          tap(215,143);
          await until(()=>view(6));
          check(reader.value(13)===5&&fullRequests===2,'retry changed the held title');
          check(!faults.length,faults.join(','));
          return true;
        }
        if(pass===0){
          scrollTo(0,0);
          const repo=document.querySelector('.tools a[aria-label="GitHub"]');
          check(repo?.href==='https://github.com/xabcos/xabcink','GitHub destination');
          const repoBox=repo.getBoundingClientRect();
          check(repoBox.width>=32&&repoBox.height>=42&&repoBox.left>=id('lang').getBoundingClientRect().right&&
                repoBox.right<=id('theme').getBoundingClientRect().left,'GitHub target');
          check(document.elementFromPoint(repoBox.x+repoBox.width/2,repoBox.y+repoBox.height/2)?.closest('a')===repo,'GitHub hit test');
        }
        screen.scrollIntoView({block:'center'});
        if (pass===2) {
          tap(422,310);
          release();
          await until(()=>view(1)&&reader.value(1)===5);
          check(reader.value(2)===3&&reader.value(4)===1&&reader.value(7)===1,'volume III resume');
          check(fullRequests===1&&!bookRequests,'reload requested redundant shelf');
          id('books').click();await until(()=>view(0));
          tap(240,143);
          check(second(),'lost original story progress');
          check(!faults.length,faults.join(','));
          localStorage.clear();
          return true;
        }
        const reloaded=pass===1;
        if (!reloaded) {tap(402,350);tap(402,350);tap(205,370)}
        release();
        if (reloaded) {
          await until(()=>id('hint').textContent.includes('重试'));
          check(!id('screen').hidden,'missing poster on failure');
          tap(214,362);
          check(id('hint').textContent.includes('正在打开'),'missing retry feedback');
          tap(402,350);
        }
        await until(second);
        check(bookRequests===(reloaded?2:1),'duplicate sample download');
        if (!reloaded) {
          check(document.documentElement.scrollWidth<=innerWidth,'page overflow');
          const rect=screen.getBoundingClientRect(),key=button.getBoundingClientRect();
          check(Math.abs(rect.width*5/3-rect.height)<0.1,'screen aspect');
          check(key.left>=rect.right&&key.right<=innerWidth+0.1&&key.width>=44&&key.height>=44,'power key target');
          check(document.querySelectorAll('.reader button').length===1&&!document.querySelector('.reader svg'),'shell');
          check(document.querySelector('nav a[href="#guide"]').offsetWidth,'guide hidden');
          if(innerWidth>=390)check(document.querySelector('nav a:last-child').offsetWidth,'orders hidden');
          check([...document.querySelectorAll('.purchase')].every(a=>a.href.endsWith('/products/xabcink?buy=1')&&a.querySelector('strong').textContent==='¥2'),'checkout');
          button.click();check(view(4)&&button.title==='唤醒','sleep');
          id('lang').click();check(button.title==='Wake'&&id('hint').textContent.includes('wake')&&label()==='Sleep'&&document.title.includes('A page'),'translation');
          button.click();check(view(1)&&label().includes('Page 2')&&button.title==='Sleep','wake');
          id('lang').click();id('theme').click();id('theme').click();
          tap(28,304,0,128,true);check(second(),'cancelled scroll turned page');
          const hold=new KeyboardEvent('keydown',{key:' ',repeat:true,cancelable:true});
          screen.dispatchEvent(hold);
          check(second()&&hold.defaultPrevented,'held space scrolled or paged');
          screen.classList.add('magnified');
          tap(69,322,156);
          check(second()&&getComputedStyle(screen).touchAction==='auto','magnified page panning');
          screen.classList.remove('magnified');
          tap(69,322,156);check(label().includes('第 1 页'),'swipe');
          tap(220,778);check(document.body.dataset.footer==='hidden','progress');
          tap(220,778);tap(240,331);check(view(2),'menu');
          tap(411,571);check(view(1)&&reader.value(6)===4,'size');
          tap(240,345);tap(70,700);check(view(0),'shelf');
          tap(215,135);check(view(1)&&reader.value(1)===0,'open story');
          tap(240,360);tap(207,577);check(reader.value(6)===1,'reset size');
          if (id('expand').offsetWidth) {
            id('expand').click();await pause();
            check(id('zoom').open&&id('shrink').getBoundingClientRect().bottom<=innerHeight+1,'expanded reading');
            check(screen.getBoundingClientRect().width>rect.width,'zoom shrank the page');
            tap(401,300);check(second(),'read while expanded');
            id('shrink').click();await until(()=>screen.closest('.reader'));
            check(second()&&document.activeElement===id('expand'),'restore page and focus');
          } else {
            check(innerHeight<=565,'missing expand control');
            tap(401,300);check(second(),'read on short screen');
          }
          sessionStorage.failOnce='1';
        }else{
          check(reader.value(8)===6&&fullRequests===0,'missing books or eager load');
          id('books').click();await until(()=>view(0));
          sessionStorage.breakFull='1';
          tap(200,462);
          check(reader.value(1)===3&&reader.value(2)===0&&fullRequests===1,'first cover');
          if (id('expand').offsetWidth) id('expand').click();
          tap(444,333);
          await until(()=>id('hint').textContent.includes('重试'));
          check(view(1)&&reader.value(2)===0,'lost cover during failed download');
          if (id('expand').offsetWidth) check(id('zoom').open&&id('notice').textContent.includes('重试'),'retry in zoom');
          tap(240,333);tap(444,333);
          await until(()=>reader.value(9)===17);
          check(!id('notice').textContent,'stale retry prompt');
          if (id('zoom').open) {id('shrink').click();await until(()=>screen.closest('.reader'))}
          check(reader.value(2)===1&&fullRequests===2,'duplicate turns or downloads');
          sessionStorage.holdRestore='1';
          for(const [slot,n] of [[3,17],[4,24],[5,13]]){
            id('books').click();await until(()=>view(0));
            tap(210,141+109*slot);
            check(view(1)&&reader.value(1)===slot&&reader.value(9)===n,'volume '+slot);
            tap(220,350);tap(160,700);check(view(3),'table of contents');
            tap(172,407);check(view(1)&&reader.value(2)===3,'jump to first prose section');
            tap(402,350);tap(433,42);check(second()&&reader.value(7)===1,'bookmark');
            button.click();button.click();check(second()&&reader.value(7)===1,'sleep and wake');
          }
        }
        check(!faults.length,faults.join(','));
        return true;
        """
        web.callAsyncJavaScript(script, arguments: ["pass": pass], in: nil, in: .page) { [self] result in
            if case .failure(let error) = result {
                print((error as NSError).userInfo["WKJavaScriptExceptionMessage"] ?? error)
                exit(1)
            }
            if pass==3 { print("PASS home \(args[2]) × \(args[3]) · input, power, zoom, gestures, checkout, all six books, retries and resume"); exit(0) }
            pass += 1
            web.reload()
        }
    }
}

let app = NSApplication.shared
app.setActivationPolicy(.prohibited)
let test = HomeTest()
DispatchQueue.main.asyncAfter(deadline: .now() + 20) { exit(2) }
app.run()
