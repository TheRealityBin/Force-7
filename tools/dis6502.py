"""Minimal 6502 disassembler for analysis.  usage: dis6502.py image.bin start end [base]"""
import sys

M = {}
def _d(ops, mode):
    for o, n in ops.items():
        M[o] = (n, mode)

modes = {
 'imp': 0, 'imm': 1, 'zp': 1, 'zpx': 1, 'zpy': 1, 'izx': 1, 'izy': 1, 'rel': 1,
 'abs': 2, 'abx': 2, 'aby': 2, 'ind': 2}
T = """
00 BRK imp|01 ORA izx|05 ORA zp|06 ASL zp|08 PHP imp|09 ORA imm|0a ASL imp|0d ORA abs|0e ASL abs
10 BPL rel|11 ORA izy|15 ORA zpx|16 ASL zpx|18 CLC imp|19 ORA aby|1d ORA abx|1e ASL abx
20 JSR abs|21 AND izx|24 BIT zp|25 AND zp|26 ROL zp|28 PLP imp|29 AND imm|2a ROL imp|2c BIT abs|2d AND abs|2e ROL abs
30 BMI rel|31 AND izy|35 AND zpx|36 ROL zpx|38 SEC imp|39 AND aby|3d AND abx|3e ROL abx
40 RTI imp|41 EOR izx|45 EOR zp|46 LSR zp|48 PHA imp|49 EOR imm|4a LSR imp|4c JMP abs|4d EOR abs|4e LSR abs
50 BVC rel|51 EOR izy|55 EOR zpx|56 LSR zpx|58 CLI imp|59 EOR aby|5d EOR abx|5e LSR abx
60 RTS imp|61 ADC izx|65 ADC zp|66 ROR zp|68 PLA imp|69 ADC imm|6a ROR imp|6c JMP ind|6d ADC abs|6e ROR abs
70 BVS rel|71 ADC izy|75 ADC zpx|76 ROR zpx|78 SEI imp|79 ADC aby|7d ADC abx|7e ROR abx
81 STA izx|84 STY zp|85 STA zp|86 STX zp|88 DEY imp|8a TXA imp|8c STY abs|8d STA abs|8e STX abs
90 BCC rel|91 STA izy|94 STY zpx|95 STA zpx|96 STX zpy|98 TYA imp|99 STA aby|9a TXS imp|9d STA abx
a0 LDY imm|a1 LDA izx|a2 LDX imm|a4 LDY zp|a5 LDA zp|a6 LDX zp|a8 TAY imp|a9 LDA imm|aa TAX imp|ac LDY abs|ad LDA abs|ae LDX abs
b0 BCS rel|b1 LDA izy|b4 LDY zpx|b5 LDA zpx|b6 LDX zpy|b8 CLV imp|b9 LDA aby|ba TSX imp|bc LDY abx|bd LDA abx|be LDX aby
c0 CPY imm|c1 CMP izx|c4 CPY zp|c5 CMP zp|c6 DEC zp|c8 INY imp|c9 CMP imm|ca DEX imp|cc CPY abs|cd CMP abs|ce DEC abs
d0 BNE rel|d1 CMP izy|d5 CMP zpx|d6 DEC zpx|d8 CLD imp|d9 CMP aby|dd CMP abx|de DEC abx
e0 CPX imm|e1 SBC izx|e4 CPX zp|e5 SBC zp|e6 INC zp|e8 INX imp|e9 SBC imm|ea NOP imp|ec CPX abs|ed SBC abs|ee INC abs
f0 BEQ rel|f1 SBC izy|f5 SBC zpx|f6 INC zpx|f8 SED imp|f9 SBC aby|fd SBC abx|fe INC abx
"""
for line in T.strip().splitlines():
    for ent in line.split('|'):
        o, n, m = ent.split()
        M[int(o, 16)] = (n, m)

def dis(mem, pc, base=0):
    o = mem[pc - base]
    if o not in M:
        return f"{pc:04x}  {o:02x}        .byte ${o:02x}", 1
    n, m = M[o]
    l = modes[m] + 1
    b = mem[pc - base: pc - base + l]
    v = b[1] if l == 2 else (b[1] | b[2] << 8 if l == 3 else 0)
    arg = {'imp': '', 'imm': f'#${v:02x}', 'zp': f'${v:02x}', 'zpx': f'${v:02x},x', 'zpy': f'${v:02x},y',
           'izx': f'(${v:02x},x)', 'izy': f'(${v:02x}),y', 'abs': f'${v:04x}', 'abx': f'${v:04x},x',
           'aby': f'${v:04x},y', 'ind': f'(${v:04x})',
           'rel': f'${(pc + 2 + (v - 256 if v > 127 else v)) & 0xffff:04x}'}[m]
    return f"{pc:04x}  {' '.join(f'{x:02x}' for x in b):9s} {n} {arg}", l

if __name__ == '__main__':
    mem = open(sys.argv[1], 'rb').read()
    pc = int(sys.argv[2], 16); end = int(sys.argv[3], 16)
    base = int(sys.argv[4], 16) if len(sys.argv) > 4 else 0
    while pc < end:
        s, l = dis(mem, pc, base)
        print(s); pc += l
