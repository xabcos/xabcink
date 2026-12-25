from pathlib import Path
import base64,os,sys
os.umask(0o077)
from release import story_pack, scan
out=Path('out')
story_pack(out/'sample.xb')
scan((out/'reader.wasm').read_bytes())
def encode(path):return base64.b64encode(path.read_bytes()).decode('ascii')
template=Path('src/preview.html').read_text().replace('@@WASM@@',encode(out/'reader.wasm'))
for key,name in [('DEVICE','device.css'),('READER','reader.js')]:
    template=template.replace('@@'+key+'@@',Path('src',name).read_text().rstrip())
credits='Noto CJK · Adobe / Google · SIL Open Font License 1.1\n'+Path('licenses/OFL-Noto.txt').read_text()
credits+='\n阅读点阵 · 基于霞鹜文楷 · SIL Open Font License 1.1\n'+Path('licenses/OFL-LXGW.txt').read_text()
credits='\n'.join(s.rstrip() for s in credits.splitlines())
for source,dest in [(out/'sample.xb',out/'xabcink.html'),(out/'private.xb',out/'我的书架.html')]:
    if source.is_file() and (source.name=="sample.xb" or "--private" in sys.argv):
        html=template.replace('@@BOOKS@@',encode(source))
        dest.write_text(html+'\n<!-- '+credits.replace('--','—')+' -->\n')
        print(dest,dest.stat().st_size)
