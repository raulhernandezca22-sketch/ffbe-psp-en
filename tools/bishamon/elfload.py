"""Carga libgame.so (ARM64) en una imagen con relocalizaciones; los símbolos externos van a stubs."""
import struct, pickle, os
SO='/tmp/apk/lib/arm64-v8a/libgame.so'
BASE=0x40000000
STUB=0x30000000     # cada import: 4 bytes en STUB + 4*i
def load():
    cache='/tmp/bmbtool/image.pkl'
    if os.path.exists(cache): return pickle.load(open(cache,'rb'))
    f=open(SO,'rb').read()
    e_phoff,=struct.unpack_from('<Q',f,0x20); e_phnum,=struct.unpack_from('<H',f,0x38)
    size=0; loads=[]; dyn=None
    for i in range(e_phnum):
        p_type,p_flags,p_off,p_va,p_pa,p_fs,p_ms,p_al=struct.unpack_from('<IIQQQQQQ',f,e_phoff+56*i)
        if p_type==1: loads.append((p_off,p_va,p_fs,p_ms)); size=max(size,p_va+p_ms)
        if p_type==2: dyn=(p_va,p_fs)
    size=(size+0xfff)&~0xfff
    img=bytearray(size)
    for off,va,fs,ms in loads: img[va:va+fs]=f[off:off+fs]
    d={}
    for i in range(dyn[1]//16):
        t,v=struct.unpack_from('<qQ',f,dyn[0]+16*i)   # dynamic está en un LOAD con off==va? usar img
    for i in range(dyn[1]//16):
        t,v=struct.unpack_from('<qQ',img,dyn[0]+16*i)
        d.setdefault(t,v)
    symtab,strtab=d[6],d[5]
    def sym(i):
        name,info,other,shndx,value,sz=struct.unpack_from('<IBBHQQ',img,symtab+24*i)
        e=img.index(b'\0',strtab+name); return img[strtab+name:e].decode(), shndx, value
    imports={}; stubs=[]
    def stub_for(n):
        if n not in imports: imports[n]=STUB+4*len(stubs); stubs.append(n)
        return imports[n]
    symcache={}
    def S(i):
        if i not in symcache:
            n,sh,v=sym(i)
            symcache[i]=(BASE+v) if sh!=0 else stub_for(n)
        return symcache[i]
    for start,sz in ((d[7],d[8]),(d[0x17],d[2])):
        for o in range(start,start+sz,24):
            r_off,r_info,r_add=struct.unpack_from('<QQq',img,o)
            typ=r_info&0xffffffff; si=r_info>>32
            if typ==1027: val=BASE+r_add
            elif typ in(1025,257): val=S(si)+r_add
            elif typ==1026: val=S(si)
            else: raise Exception('reloc %d'%typ)
            struct.pack_into('<Q',img,r_off,val&0xffffffffffffffff)
    # tabla de símbolos exportados
    exports={}
    nsym=struct.unpack_from('<I',img,d[4]+4)[0]   # DT_HASH nchain
    for i in range(nsym):
        n,sh,v=sym(i)
        if sh!=0 and n: exports[n]=BASE+v
    res=(bytes(img),stubs,exports)
    pickle.dump(res,open(cache,'wb'))
    return res
if __name__=='__main__':
    img,stubs,ex=load(); print(len(img)//2**20,'MB',len(stubs),'imports',len(ex),'exports')
    print([s for s in stubs][:80])
