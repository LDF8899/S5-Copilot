"""Additional Q strip checks run inside the 4.1.0 L2 route fixture."""
from pathlib import Path
import struct


def check_slots(host, ids, owner, cells, table, slots, draws, read, put):
    from lc3curve_routes import BOX, CELLS, CLOCK, KEY, ROUTER, ROW, ROWS, SLOTS, STRIP, MOVING, PB
    g, state = host.g, host.state
    header = (Path.cwd()/'plugins/lc3curve_curves.h').read_text(encoding='utf8')
    rows = header.split('log_extra_d48[LOG_CURVE_EXTRA][48] = {')[1].split('};')[0]
    packets = [host.orig, host.target] + [
        host.orig[:24] + struct.pack('<48H', *map(int, row.strip(' {},').split(',')))
        for row in rows.splitlines() if row.strip()]
    def configure(pins):
        for c in range(1,8):
            host.call(host.base+host.plg['q_set'],c,int(c in pins))
            assert host.call(host.base+host.plg['q_get'],c)==int(c in pins)
        mask=sum(1<<(c-1) for c in pins)
        assert state('q_pins')==mask and state('q_handle')!=0xffffffff
        put(host.base+host.plg['q_pins'],mask^127)
        host.call(host.base+host.plg['q_restore'],0)
        assert state('q_pins')==mask, 'KV restoration failed'
        put(0x0b3939d8,1,1)
        host.call(host.base+host.plg['q_set'],1,int(1 not in pins))
        put(0x0b3939d8,0,1)
        assert state('q_pins')==mask, 'Q list edited while recording'

    def check(pins,rank,snapshot=None):
        draws.clear()
        put(CLOCK,(read(CLOCK)+300)&0xffffffff)
        host.call(STRIP,BOX)
        n=len(pins)
        base=host.base+host.plg['frame']+248
        projected=ids[:15]+[10]*n+ids[15:]
        assert draws==[base+52*i for i in range(len(projected))],(len(draws),len(projected))
        data=g.rmem(base,len(projected)*52)
        for i,sid in enumerate(projected):
            off=i*52
            x=struct.unpack_from('<H',data,off)[0]
            dx=struct.unpack_from('<h',data,off+38)[0]
            assert x+dx==58+i*92-1054-rank*92,(i,x,dx,rank)
            assert struct.unpack_from('<I',data,off+16)[0]==sid
            assert data[off+12]==int(15<=i<15+n)
        assert g.rmem(BOX,248)==owner and g.rmem(CELLS,len(cells))==cells
        assert g.rmem(ROWS,226)==table and g.rmem(SLOTS,98)==slots
        host.tick()
        host.draw(snapshot)
        assert state('surface_ok') and read(ROW+2,2)==10
        if snapshot:
            from PIL import Image
            with Image.open(Path.cwd()/'out'/(snapshot+'.png')) as image:
                for j in range(1,n+1):
                    x=round((333+(j-rank)*92)*4/3)
                    if 119<=x<=769:
                        pixels=list(image.crop((x-12,559,x+48,607)).convert('RGB').getdata())
                        assert sum(r>160 and g>80 and (b<90 if j==rank else b>160)
                                   for r,g,b in pixels)>40,(snapshot,j,x,'missing Q label')

    for pins in ((1,3,4),(2,5,7),tuple(range(1,8))):
        configure(pins)
        check(pins,0)
        for key,positions in ((17,range(1,len(pins)+1)),(16,range(len(pins)-1,-1,-1))):
            for rank in positions:
                host.call(ROUTER,KEY,key)
                c=pins[rank-1] if rank else 0
                assert state('armed_curve')==c and not state('receipt'),(pins,key,rank,state('armed_curve'))
                host.publish(packets[c])
                assert state('receipt')==state('armed') and bool(state('armed'))==bool(c)
                check(pins,rank,f'q-multi-{len(pins)}-{c}' if key==17 else None)
                if key==17 and rank==len(pins):
                    for code,sid in ((17,12),(16,10)):
                        host.call(ROUTER,KEY,code)
                        assert read(ROW+2,2)==sid and read(MOVING,1)
                        host.call(0x068B910A)
                        for off,n in ((0xACA,1),(0xAD4,4),(0x3AE2,14),(0x3CBC,4),(0x3CC5,1)):
                            g.wmem(PB+off,g.rmem(0x08CC0D90+off,n))
                        host.tick()
                        host.publish(packets[c if code==16 else 0])
                    assert state('armed_curve')==c and state('receipt')==state('armed')!=0
                    check(pins,rank)
    configure(())
    draws.clear()
    host.call(STRIP,BOX)
    assert not state('position') and draws==[CELLS+52*i for i in range(len(ids))]
    g.wmem(BOX,owner)
    g.wmem(CELLS,cells)
    configure((1,))
    check((1,),0)
    print('[PASS] Q multi: sparse sets, all 7, zero, bidirectional dial, PB1 layout and receipts')
