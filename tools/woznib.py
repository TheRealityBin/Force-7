import sys,struct
d=open(sys.argv[1],'rb').read()
p=12;ch={}
while p+8<=len(d):
    cid=d[p:p+4]; ln=struct.unpack('<I',d[p+4:p+8])[0]; ch[cid]=(p+8,ln); p+=8+ln
to=ch[b'TRKS'][0]; tmap=d[ch[b'TMAP'][0]:ch[b'TMAP'][0]+160]
def nibs(t):
    o=to+t*6656; nb=struct.unpack('<H',d[o+6648:o+6650])[0]; bits=d[o:o+6646]
    out=[];sr=0
    for b in range(nb*2):
        i=b%nb; bit=(bits[i>>3]>>(7-(i&7)))&1
        sr=((sr<<1)|bit)&0xff
        if sr&0x80: out.append(sr); sr=0
    return nb,out
for t in map(int,sys.argv[2:]):
    nb,n=nibs(t)
    print('track',t,'bits',nb,'nibbles/2rev',len(n))
    s=bytes(n)
    import re
    for m in re.finditer(rb'\xd5\xaa.', s[:len(s)//2+20]):
        i=m.start(); print('  @%d %s'%(i, s[i:i+14].hex()))
