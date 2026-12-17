#!/usr/bin/env python3
"""Integration checks for SFO discovery and normal keyboard events."""
import itertools
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib

root = Path(__file__).resolve().parents[1]
exe = root / 'build/vita_launcher'

def make_sfo(values):
    keys=bytearray(); data=bytearray(); entries=[]
    for key,value in values.items():
        keyoff=len(keys); keys.extend(key.encode()+b'\0')
        encoded=value.encode()+b'\0'; off=len(data); data.extend(encoded)
        while len(data)%4: data.append(0)
        entries.append(struct.pack('<HHIII',keyoff,0x0204,len(encoded),len(encoded),off))
    key_start=20+16*len(entries); data_start=key_start+len(keys)
    return struct.pack('<IIIII',0x46535000,0x101,key_start,data_start,len(entries))+b''.join(entries)+keys+data

rate = subprocess.run([str(exe), '--test-rate'], cwd=root, text=True, capture_output=True)
assert rate.returncode == 0 and 'rate: PASS' in rate.stderr, rate.stderr

history_order = subprocess.run([str(exe), '--test-history'], cwd=root, text=True, capture_output=True)
assert history_order.returncode == 0 and 'history order: PASS' in history_order.stderr, history_order.stderr

charge = subprocess.run([str(exe), '--test-charge'], cwd=root, text=True, capture_output=True)
assert charge.returncode == 0 and 'charge: PASS' in charge.stderr, charge.stderr

store = subprocess.run([str(exe), '--test-store'], cwd=root, text=True, capture_output=True)
assert store.returncode == 0 and 'store: PASS' in store.stderr, store.stderr

signal = subprocess.run([str(exe), '--test-signal'], cwd=root, text=True, capture_output=True)
assert signal.returncode == 0 and 'signal: PASS' in signal.stderr, signal.stderr

title = subprocess.run([str(exe), '--test-title'], cwd=root, text=True, capture_output=True)
assert title.returncode == 0 and 'title: PASS' in title.stderr, title.stderr

capital = subprocess.run([str(exe), '--test-capital'], cwd=root, text=True, capture_output=True)
assert capital.returncode == 0 and 'capital: PASS' in capital.stderr, capital.stderr

repeat = subprocess.run([str(exe), '--test-repeat'], cwd=root, text=True, capture_output=True)
assert repeat.returncode == 0 and 'repeat: PASS' in repeat.stderr, repeat.stderr

def make_png(w, h, rgb):
    def chunk(kind, data):
        return struct.pack('>I',len(data))+kind+data+struct.pack('>I',zlib.crc32(kind+data)&0xffffffff)
    pixels=(b'\x00'+bytes(rgb)*w)*h
    return b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(pixels))+chunk(b'IEND',b'')

def bmp_pixel(path,x,y):
    data=path.read_bytes();offset=struct.unpack_from('<I',data,10)[0];width,height=struct.unpack_from('<ii',data,18)
    bpp=struct.unpack_from('<H',data,28)[0];assert bpp==32,bpp
    if height>0:y=height-1-y
    start=offset+(y*width+x)*4
    b,g,r=data[start:start+3];return r,g,b

with tempfile.TemporaryDirectory(prefix='vita-launcher-test-') as tmp:
    # A separate launch history per run keeps card order independent of local state.
    runs=itertools.count()
    def own_history():return ['--history',str(Path(tmp)/f'history-{next(runs)}.txt')]
    # DEMO00004 is the latest launch, so it is the initially selected demo card.
    demo_history=''.join(f'DEMO0000{n} {200 if n==4 else 100} {9 if n==4 else n}\n' for n in range(1,9))
    demo_history_file=Path(tmp)/'demo-history.txt';demo_history_file.write_text(demo_history)
    lib=Path(tmp)/'app'; item=lib/'ABCD12345'/'sce_sys'; item.mkdir(parents=True)
    (item/'param.sfo').write_bytes(make_sfo({'TITLE':'Проверка игры','TITLE_ID':'ABCD12345','CATEGORY':'gd'}))
    broken=lib/'BROK00001'/'sce_sys'; broken.mkdir(parents=True); (broken/'param.sfo').write_bytes(b'broken')
    listed=subprocess.run([str(exe),*own_history(),'--library',str(lib),'--list'],cwd=root,check=True,text=True,capture_output=True).stdout
    # The built-in store card is always present; the broken SFO is skipped.
    assert sorted(listed.splitlines())==['ABCD12345\tПроверка игры\tgd','HZNSTR001\tHorizon Store\tmg'],repr(listed)
    cases = {'PCSB00542':('gd','Vita'), 'PSPEMU001':('gd','PSP'),
             'PSOEMU001':('gd','PSOne'), 'VITASHELL':('gd','App'),
             'PSPG00001':('UG','PSP'), 'PSXG00001':('ME','PSOne')}
    for app_id,(category,expected) in cases.items():
        folder=lib/app_id/'sce_sys';folder.mkdir(parents=True)
        (folder/'param.sfo').write_bytes(make_sfo({'TITLE':app_id,'CATEGORY':category}))
    classified=subprocess.run([str(exe),*own_history(),'--library',str(lib),'--classify'],cwd=root,check=True,text=True,capture_output=True).stdout
    mapped={fields[0]:fields[2] for line in classified.splitlines() if len(fields:=line.split('\t'))==3}
    assert mapped['ABCD12345']=='Homebrew',mapped
    for app_id,(_,expected) in cases.items():assert mapped[app_id]==expected,(app_id,mapped)
    legacy=Path(tmp)/'legacy-categories.txt';legacy.write_text('ABCD12345 PS1\n')
    legacy_result=subprocess.run([str(exe),*own_history(),'--library',str(lib),'--classify','--categories',str(legacy)],cwd=root,check=True,text=True,capture_output=True).stdout
    assert 'ABCD12345\tПроверка игры\tPSOne' in legacy_result,legacy_result
    (item/'icon0.png').write_bytes(make_png(128,128,(20,230,40)))
    (item/'pic0.png').write_bytes(make_png(960,544,(220,20,30)))
    env=os.environ.copy();env['SDL_VIDEODRIVER']='dummy'
    shot=Path(tmp)/'shot.bmp'
    subprocess.run([str(exe),*own_history(),'--library',str(lib),'--shot',str(shot),'--frames','65'],cwd=root,env=env,check=True,timeout=15)
    icon=bmp_pixel(shot,100,235); background=bmp_pixel(shot,400,70)
    assert icon[1]>icon[0]*3 and icon[1]>icon[2]*3,icon
    assert max(background)<100,background
    assert sum(background)>0,background
    corner=bmp_pixel(shot,52,173);assert corner[1]>corner[0]*3,(corner,icon)  # cards are square
    dimshot=Path(tmp)/'dim.bmp'
    subprocess.run([str(exe),*own_history(),'--library',str(lib),'--test-dim','--shot',str(dimshot),'--frames','200'],cwd=root,env=env,check=True,timeout=30)
    dim_background=bmp_pixel(dimshot,400,70)
    assert sum(dim_background)<sum(background)*0.3,(background,dim_background)
    subprocess.run([str(exe),*own_history(),'--library',str(lib),'--test-dim','--test-wake','--shot',str(dimshot),'--frames','65'],cwd=root,env=env,check=True,timeout=15)
    awake_background=bmp_pixel(dimshot,400,70)
    assert abs(awake_background[0]-background[0])<=2,(background,awake_background)
    # Prefer pic0, then either LiveArea background name; missing art falls back safely.
    live=item/'livearea'/'contents';live.mkdir(parents=True)
    (live/'bg0.png').write_bytes(make_png(840,500,(10,20,230)))
    (item/'pic0.png').unlink()
    subprocess.run([str(exe),*own_history(),'--library',str(lib),'--shot',str(shot),'--frames','65'],cwd=root,env=env,check=True,timeout=15)
    bg=bmp_pixel(shot,400,70);assert bg==background,(bg,background)
    (live/'bg0.png').rename(live/'bg.png')
    subprocess.run([str(exe),*own_history(),'--library',str(lib),'--shot',str(shot),'--frames','65'],cwd=root,env=env,check=True,timeout=15)
    bg=bmp_pixel(shot,400,70);assert bg==background,(bg,background)
    (live/'bg.png').unlink()
    subprocess.run([str(exe),*own_history(),'--library',str(lib),'--shot',str(shot),'--frames','65'],cwd=root,env=env,check=True,timeout=15)
    bg=bmp_pixel(shot,400,70);assert bg[2]<100,bg
    categories=Path(tmp)/'categories.txt'
    category_test=subprocess.run([str(exe),'--history',str(demo_history_file),'--test-category','--categories',str(categories)],cwd=root,env=env,text=True,capture_output=True,timeout=15)
    assert category_test.returncode==0 and 'category: PASS' in category_test.stderr,category_test.stderr
    assert categories.read_text().strip()=='DEMO00004 Vita'
    restored=subprocess.run([str(exe),*own_history(),'--classify','--categories',str(categories)],cwd=root,check=True,text=True,capture_output=True).stdout
    assert 'DEMO00004\tArcade\tVita' in restored,restored
    store_dir=lib/'PSVAS1178'/'sce_sys';store_dir.mkdir(parents=True)
    (store_dir/'param.sfo').write_bytes(make_sfo({'TITLE':'PSVitaAlive','CATEGORY':'gd'}))
    store_listing=subprocess.run([str(exe),*own_history(),'--library',str(lib),'--list'],cwd=root,check=True,text=True,capture_output=True).stdout
    assert 'HZNSTR001\tHorizon Store\tmg' in store_listing and 'PSVAS1178' in store_listing,store_listing
    subprocess.run([str(exe),*own_history(),'--library',str(lib),'--shot',str(shot),'--frames','65'],cwd=root,env=env,check=True,timeout=15)
    store_icon=bmp_pixel(shot,20,200);assert store_icon[2]>store_icon[1] and store_icon[2]>store_icon[0],store_icon
    selected_border=bmp_pixel(shot,46,200);assert selected_border[2]>180 and selected_border[2]>selected_border[0]*2,selected_border
    # The pinned store must not load even a valid installed picture as its background.
    store_only=Path(tmp)/'store-only'/'PSVAS1178'/'sce_sys';store_only.mkdir(parents=True)
    (store_only/'param.sfo').write_bytes(make_sfo({'TITLE':'PSVitaAlive','CATEGORY':'gd'}))
    (store_only/'pic0.png').write_bytes(make_png(960,544,(240,0,0)))
    live_store=store_only/'livearea'/'contents';live_store.mkdir(parents=True)
    (live_store/'bg0.png').write_bytes(make_png(840,500,(240,0,0)))
    subprocess.run([str(exe),*own_history(),'--library',str(store_only.parents[1]),'--shot',str(shot),'--frames','65'],cwd=root,env=env,check=True,timeout=15)
    store_bg=bmp_pixel(shot,400,70);assert max(store_bg)<70,store_bg
    idle=subprocess.run([str(exe),*own_history(),'--test-idle'],cwd=root,env=env,text=True,capture_output=True,timeout=10)
    assert idle.returncode==0 and 'idle: PASS' in idle.stderr,idle.stderr
    settings_file=Path(tmp)/'settings.txt'
    settings_test=subprocess.run([str(exe),*own_history(),'--test-settings','--settings',str(settings_file)],cwd=root,env=env,text=True,capture_output=True,timeout=15)
    assert settings_test.returncode==0 and 'settings: PASS' in settings_test.stderr,settings_test.stderr
    saved_settings=dict(line.split() for line in settings_file.read_text().splitlines())
    assert saved_settings['start_category']=='2' and saved_settings['dim_delay']=='2',saved_settings
    language_file=Path(tmp)/'language-settings.txt';language_file.write_text('language 0\n')  # independent of the Mac locale
    language_test=subprocess.run([str(exe),*own_history(),'--test-language','--settings',str(language_file)],cwd=root,env=env,text=True,capture_output=True,timeout=15)
    assert language_test.returncode==0 and 'language: PASS' in language_test.stderr,language_test.stderr
    assert 'language 1' in language_file.read_text(),language_file.read_text()
    language_reload=subprocess.run([str(exe),*own_history(),'--test-settings','--settings',str(language_file)],cwd=root,env=env,text=True,capture_output=True,timeout=15)
    assert language_reload.returncode==0 and 'settings: PASS' in language_reload.stderr,language_reload.stderr
    assert 'language 1' in language_file.read_text(),language_file.read_text()
    launches=Path(tmp)/'last_launches.txt';launches.write_text(demo_history)
    for expected_order in (10,11):
        launch=subprocess.run([str(exe),'--test-launch','--history',str(launches)],cwd=root,env=env,text=True,capture_output=True,timeout=15)
        assert launch.returncode==0 and 'launch history: PASS' in launch.stderr,launch.stderr
        saved={fields[0]:(int(fields[1]),int(fields[2])) for line in launches.read_text().splitlines() if (fields:=line.split())}
        assert saved['DEMO00004'][0]>200 and saved['DEMO00004'][1]==expected_order,saved
        assert max(saved,key=lambda app:saved[app][1])=='DEMO00004',saved
    test=subprocess.run([str(exe),*own_history(),'--test-controls'],cwd=root,env=env,text=True,capture_output=True,timeout=15)
    assert test.returncode==0 and 'controls: PASS' in test.stderr and 'home: PASS' in test.stderr,(test.returncode,test.stderr)
print('PASS: SFO discovery, PNG cover, asynchronous background and LiveArea fallback, keyboard navigation, hold repeat, category persistence, uppercase, pinned store, idle power saving, screen dimming, charging animation and last-launch sorting')
