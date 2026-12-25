#!/usr/bin/env python3
"""Prepare text-only, reflowable EPUBs for a small offline device. No external fetches."""
import os, posixpath, re, struct, subprocess, sys, zlib
from pathlib import Path
from urllib.parse import unquote, urlsplit
from zipfile import ZipFile
from xml.etree import ElementTree as ET
from html.parser import HTMLParser
from demo import books
os.umask(0o077)
ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'out'

def clean(s):
    return re.sub(r'\s+',' ',s.replace('\u200b','').replace('\ufeff','')).strip()

class Prose(HTMLParser):
    def __init__(self):
        super().__init__(); self.skip=0; self.lines=[]; self.title=[]; self.line=''; self.head=False
    def flush(self):
        s=clean(self.line)
        if s: (self.title if self.head else self.lines).append(s)
        self.line=''
    def handle_starttag(self,tag,attrs):
        if self.head and tag in ('p','div','br','li','section','blockquote'):
            self.line+=' ';return
        if tag in ('head','script','style','nav','svg'): self.skip+=1
        if tag in ('p','div','br','li','section','blockquote') or re.fullmatch('h[1-6]',tag):
            self.flush(); self.head=tag.startswith('h')
    def handle_endtag(self,tag):
        if self.head and tag in ('p','div','br','li','section','blockquote'):
            self.line+=' ';return
        if tag in ('head','script','style','nav','svg'): self.skip=max(0,self.skip-1)
        if tag in ('p','div','li','section','blockquote') or re.fullmatch('h[1-6]',tag):
            self.flush(); self.head=False
    def handle_data(self,s):
        if not self.skip: self.line+=s

def epub(path):
    with ZipFile(path) as z:
        def read(p):
            if p.startswith(('/','../')): raise ValueError('Invalid EPUB resource')
            return z.read(p)
        opf=ET.fromstring(read('META-INF/container.xml')).find('.//{*}rootfile').attrib['full-path']
        package=ET.fromstring(read(opf))
        def relative(base,href):
            u=urlsplit(href)
            if u.scheme or u.netloc:raise ValueError("External resource")
            return posixpath.normpath(posixpath.join(posixpath.dirname(base),unquote(u.path)))
        title=clean(package.findtext('.//{*}title',getattr(path,'stem','')))
        author=clean(package.findtext('.//{*}creator','佚名'))
        items={i.get('id'):i for i in package.findall('.//{*}manifest/{*}item')}
        labels={}
        for item in items.values():
            if item.get('media-type')=='application/x-dtbncx+xml':
                ncx=relative(opf,item.get('href'))
                for pt in ET.fromstring(read(ncx)).findall('.//{*}navPoint'):
                    content=pt.find('{*}content')
                    if content is not None:
                        labels.setdefault(relative(ncx,content.get('src')),clean(pt.findtext('{*}navLabel/{*}text','')))
        chapters=[]
        for ref in package.findall('.//{*}spine/{*}itemref'):
            item=items[ref.get('idref')]
            if 'nav' in item.get('properties','').split() or ref.get('linear')=='no': continue
            if item.get('media-type') not in ('application/xhtml+xml','text/html'): continue
            p=relative(opf,item.get('href'))
            raw=read(p).decode('utf-8-sig')
            h=Prose(); h.feed(raw); h.close(); h.flush()
            if not h.lines or (raw.count('<a ')>=4 and len(''.join(h.lines))<600 and not h.title): continue
            if labels.get(p) in ('目录','目 录','Contents'): continue
            head=h.title[0] if h.title else labels.get(p) or '第 %d 节'%(len(chapters)+1)
            if len(h.title)>1: # Preserve extra headings in the original flow.
                h=Prose(); h.feed(re.sub(r'(<\/?)h[1-6](?=[ >])',r'\1p',raw)); h.close(); h.flush()
                if h.lines and h.lines[0]==head:h.lines.pop(0)
            if h.lines:chapters.append((head,'\n'.join(h.lines)))
        if not chapters:raise ValueError('No supported prose in '+getattr(path,'name','EPUB'))
        return title,author,chapters

def bmp(s):
    return ''.join(c if ord(c)<=65535 else '□' for c in s)

def raster(face, n, chars):
    path = OUT/'glyph.tmp'
    result = subprocess.run([OUT/'glyphs', face, str(n), path], check=True,
                            input=''.join(chars).encode('utf-16-le'), stdout=subprocess.PIPE)
    bits = path.read_bytes()
    path.unlink()
    assert len(bits) == len(chars) * ((n*n+7)//8)
    return bits, result.stdout.decode()

def glyph_index(chars):
    # Each group of 16 Unicode points has a mask and the first glyph's slot.
    masks = [0]*4096
    for ch in chars:
        masks[ord(ch)//16] |= 1 << (ord(ch)%16)
    result = bytearray()
    slot = 0
    for mask in masks:
        result.extend(struct.pack('<HH', mask, slot))
        slot += bin(mask).count('1')
    assert slot == len(chars)
    return result

def delta_table(table, n):
    # One seek per character. Each mask covers eight bytes of the XOR of
    # neighboring rows. Store only the nonzero bytes, in their original order.
    pitch, row = n*n//8, n//8
    assert n % 8 == 0 and len(table) % pitch == 0
    count = len(table)//pitch
    output = bytearray(4*(count+1))
    for slot in range(count):
        struct.pack_into('<I', output, 4*slot, len(output))
        start = slot*pitch
        for i in range(start, start+pitch, 8):
            mask = len(output)
            output.append(0)
            for j in range(i, i+8):
                value = table[j] ^ (table[j-row] if j >= start+row else 0)
                if value:
                    output[mask] |= 1 << (j-i)
                    output.append(value)
    struct.pack_into('<I', output, 4*count, len(output))
    return output

def generate(lib,output,system=False,*,covers=None):
    if not 0<len(lib)<=32: raise ValueError('Use 1–32 books')
    header=bytearray(48+20*len(lib))
    def field(addr,*args):struct.pack_into('<'+'I'*len(args),header,addr,*args)
    def string(s):
        off=len(header); header.extend(bmp(s).encode('utf-16-le')+b'\0\0')
        return off
    field(0,int.from_bytes(b'XBL3','little'),0,len(lib),48)
    names=''; alltext=''
    for i,(title,author,chapters) in enumerate(lib):
        if not 0<len(chapters)<=4096: raise ValueError('Chapter limit')
        names+=title+author
        d=len(header); header.extend(bytes(12*len(chapters)))
        key=zlib.crc32((title+'\0'+author+'\0'+chapters[0][1][:128]).encode())
        field(48+i*20,key,string(title),string(author),len(chapters),d)
        for j,(head,body) in enumerate(chapters):
            names+=head; alltext+=body
            if not 0<len(body)<=128000:raise ValueError('Chapter length outside 1–128000')
            field(d+12*j,string(head),string(body),len(body))
            if j==0 and covers and title in covers:
                # Web cover chapter. The reader checks the marker, terminator and byte span.
                assert body=='\ufffc' and len(covers[title])==744*60
                header.extend(covers[title])
        print(i+1,len(chapters),'chapters',sum(len(b) for _,b in chapters),'characters')
    common=''.join(chr(i) for i in range(32,127))+'…□、，。·《》「」—'+'零一二三四五六七八九十百'
    if system:
        common+=''.join(bytes([h,l]).decode("gb2312","ignore") for h in range(0xb0,0xf8) for l in range(161,255))
        common+='〇○…—–‘’“”·【】「」『』〈〉《》〔〕　、。！？：；（）－．，～￥％＂＇＆《》℃°'
        common+=''.join(chr(int(c,16)) for c in '510d 5570 625e 6818 75a2 89a9 8e0e 8066 8a11 6031 668d'.split())
        # Latin names, currency, kana and common variant forms in printed editions.
        common+=''.join(map(chr,range(0x3041,0x3094)))+''.join(map(chr,range(0x30a1,0x30f7)))
        common+='É×åèéöāŁ€報導戦戻昇書産編義聞製镕長｜'
    ui = ''.join(re.findall(r'u"([^"]*)"', (ROOT/'src/reader.cpp').read_text()))
    chars = sorted(set(bmp(common+names+ui+'插图佚名'+alltext))-set('\n\r\t'))
    if covers:
        chars.remove('\ufffc')  # The image marker has no printed glyph.
    ascii_chars = [c for c in chars if ord(c)<128]
    han = chars[len(ascii_chars):]
    controls = [chr(i) for i in range(32,127)] + sorted(c for c in set(ui) if ord(c)>=128)
    interface = ['#pragma once', 'static const unsigned short uiPoints[]={' +
                 ','.join(str(ord(c)) for c in controls)+'};']
    widths = []
    serif = OUT/'vendor/NotoSerifSC-SemiBold.otf'
    header.extend(bytes(-len(header)%4))
    header.extend(glyph_index(chars))
    for i,n in enumerate((18,24,32,36,48,64)):
        if not i:
            small=[c for c in chars if c!='Ł']
            table, advances = raster(OUT/'vendor/NotoSansSC-Regular.otf', n, small)
            if len(small)!=len(chars):
                extra,_=raster(OUT/'vendor/LXGWWenKai-Medium.ttf',n,['Ł'])
                at=chars.index('Ł')*((n*n+7)//8)
                table=table[:at]+extra+table[at:]
        else:
            # Body text and large titles share the same native-size Kai glyphs.
            latin, advances = raster(serif, n, ascii_chars)
            kai, _ = raster(OUT/'vendor/LXGWWenKai-Medium.ttf', n, han)
            table = latin+kai
            if n % 8 == 0:
                table = delta_table(table, n)
        widths.append('{'+advances+'},')
        field(16+i*4,len(header))
        header.extend(struct.pack('<II',len(chars),n)+table)
    # Controls keep their original sizes independently of the five reading faces.
    for i,n in enumerate((22,26,30)):
        fixed, advances = raster(serif, n, controls)
        interface.append('static const unsigned char ui'+str(i+1)+'[]={'+
                         ','.join(map(str,fixed))+'};')
        widths.append('{'+advances+'},')
    if not covers:
        (OUT/'interface.h').write_text('\n'.join(interface)+'\n')
    field(44,4 if covers else 3)  # Format 4 adds monochrome cover pages to the web collection.
    field(4,len(header)); field(40,zlib.crc32(header[48:]))
    # Keep both sets of legacy title metrics for independently opened old packs.
    for n in (33,42,34,38):
        _, advances = raster(serif, n, ascii_chars)
        widths.append('{'+advances+'},')
    if not covers:
        (OUT/'widths.h').write_text("static const unsigned char widths[13][95]={\n"+'\n'.join(widths)+"\n};\n")
    if len(header)>(6 if system else 5)*1024*1024:raise ValueError('Pack exceeds memory budget')
    output.write_bytes(header)
    print(output.name,len(header),'bytes')
if __name__=='__main__':
    if sys.argv[1:]==['--system']:generate(books,OUT/'system.xb',True)
    elif len(sys.argv)>1:generate([epub(Path(p)) for p in sys.argv[1:]],OUT/'private.xb')
    else:generate(books,OUT/'sample.xb')
