import sys,struct
d=open(sys.argv[1],'rb').read()
print(d[:8])
p=12; chunks={}
while p+8<=len(d):
    cid=d[p:p+4]; ln=struct.unpack('<I',d[p+4:p+8])[0]; chunks[cid]=(p+8,ln); print(cid,ln); p+=8+ln
o,l=chunks[b'INFO']; info=d[o:o+l]; print('info ver',info[0],'type',info[1],'wp',info[2],'sync',info[3],'cleaned',info[4],'creator',info[5:37].decode(errors='ignore').strip(), 'extra',info[37:46].hex())
o,l=chunks[b'TMAP']; tmap=d[o:o+160]; print('tmap',' '.join('%02x'%x for x in tmap))
if b'META' in chunks:
    o,l=chunks[b'META']; print(d[o:o+l].decode(errors='ignore'))
o,l=chunks[b'TRKS']
if d[:4]==b'WOZ2':
    for t in range(160):
        sb,bc,bits=struct.unpack('<HHI',d[o+t*8:o+t*8+8])
        if bc: print('trk',t,'start',sb,'blocks',bc,'bits',bits)
