"""Validate the firmware assets and collect component notices."""
from pathlib import Path
import hashlib, re, struct, zlib
from demo import books

if not __debug__:
    raise RuntimeError("Do not disable assertions when building releases")

# Pairs of sample and system digests, reviewed together. CoreText varies slightly
# by OS, with unchanged glyph indexes and advances. See docs/verification.md.
APPROVED = {
    ('306e69702d070600d572b625dc1e67cee2f86aeff095fc7d1f71c6dabf100ce5',
     '5e357e163d62f3e18cc17576433a27cfd8ad76b2af2907b04db784f87955870c'),  # macOS 27.3
    ('6cd86ab5fcf80f5f2e3297e67a315379f8652c88f6caa914a62da2b25c74310c',
     '4ca1ae9455d5cecfd817cf4c63fcef8ba9b52efcbf1c16a95d58ba42efcf7d6a'),  # macOS 26.7.3
}


def public_book(path):
    names = ('sample.xb', 'system.xb')
    assert path.name in names
    data = story_pack(path)
    packs = (data if n == path.name else path.with_name(n).read_bytes() for n in names)
    assert tuple(hashlib.sha256(p).hexdigest() for p in packs) in APPROVED, 'Unreviewed story pack pair'
    return data


def story_pack(path):
    # CoreText can rasterize different pixels across OS releases. Local development
    # checks text and integrity. Distribution also pins every byte via public_book.
    data=path.read_bytes()
    scan(data)
    assert struct.unpack_from('<II',data,40)==(zlib.crc32(data[48:]),3)
    assert struct.unpack_from('<4sIII',data)==(b'XBL3',len(data),3,48)
    assert [t for t,_,_ in books]==['海上的月亮','林间来信','夜航手记']
    for i,(title,author,chapters) in enumerate(books):
        name,by,count,table=struct.unpack_from('<IIII',data,52+20*i)
        assert count==len(chapters)
        def check(pos,text):
            assert data.startswith(text.encode('utf-16-le')+b'\0\0',pos)
        check(name,title)
        check(by,author)
        for j,(heading,body) in enumerate(chapters):
            label,text,size=struct.unpack_from('<III',data,table+12*j)
            assert size==len(body)
            check(label,heading)
            check(text,body)
    return data

def scan(data):
    assert not re.search(rb'(/Users/[A-Za-z0-9_.-]+/|-----BEGIN [ A-Z]*PRIVATE KEY-----|xsk_[a-f0-9]{64}|xio_[0-9a-f]{32}_|gh[pousr]_[A-Za-z0-9]{36}|github_pat_[A-Za-z0-9_]{20})',data), 'Private material in build'

def third_party(root):
    import json
    build=json.loads((root/'firmware/project_description.json').read_text())
    idf=Path(build['idf_path'])/'components'
    terms={}
    for name,src in {
        'FreeRTOS':'freertos/FreeRTOS-Kernel/LICENSE.md',
        'lwIP':'lwip/lwip/COPYING',
        'WPA':'wpa_supplicant/README',
        'MbedTLS':'mbedtls/mbedtls/LICENSE',
        'Newlib':'newlib/COPYING.NEWLIB',
        'HTTP-Parser':'http_parser/LICENSE.txt',
        'Espressif-WiFi':'esp_wifi/lib/LICENSE',
        'Espressif-PHY':'esp_phy/lib/LICENSE',
        'Espressif-Coex':'esp_coex/lib/LICENSE'
    }.items():
        terms[name]=(idf/src).read_bytes()
    terms['FreeRTOS']=b'Copyright (C) 2021 Amazon.com, Inc. or its affiliates. All Rights Reserved.\nESP-IDF modifications 2023-2024 Espressif Systems (Shanghai) CO LTD\n'+terms['FreeRTOS']
    terms['WPA']=(idf/'wpa_supplicant/COPYING').read_bytes()+b'\n\n'+terms['WPA']
    for name,source in [('FatFs','fatfs/src/ff.c'),('Xtensa','xtensa/xtensa_intr.c')]:
        notice=(idf/source).read_bytes().split(b'*/',1)[0]
        assert b'Copyright' in notice and len(notice)<4096
        terms[name]=notice+b'*/\n'
    terms['TLSF']=Path('licenses/TLSF.txt').read_bytes()
    gcc=Path(build['c_compiler']).parent.parent/'share/licenses/gcc'
    terms['GCC-Runtime']=(gcc/'COPYING.RUNTIME').read_bytes()+b'\n'+(gcc/'COPYING3').read_bytes()
    return {'licenses/'+name+'.txt':data for name,data in terms.items()}

if __name__=='__main__':
    public_book(Path('out/sample.xb'))
