def load(p):
    d={}
    for ln in open(p):
        a=ln.split()
        if len(a)==3: d[(int(a[0]),int(a[1]))]=bytes.fromhex(a[2])
    return d
C=load("test/carpet_c.txt"); D=load("test/carpet_dro50.txt")
frames=sorted({f for(f,b) in C} & {f for(f,b) in D})
def keyons(src):
    ev=[]; prev={}
    for f in frames:
        for b in (0,1):
            reg=src[(f,b)]
            for ch in range(9):
                b0=reg[0xB0+ch]; a0=reg[0xA0+ch]; on=(b0>>5)&1
                if on and not prev.get((b,ch),0):
                    ev.append((b,ch,f,((b0&3)<<8)|a0,(b0>>2)&7))
                prev[(b,ch)]=on
    return sorted(ev)
ce=keyons(C); de=keyons(D)
print(f"{'bank/ch':8} {'C(frame fnum blk)':22} {'DRO(frame fnum blk)':22} dt")
for (cb,cc,cf,cfn,cbl),(db,dc,df,dfn,dbl) in zip(ce,de):
    tag="" if(cb,cc)==(db,dc) else " <CHAN MISMATCH>"
    fnok="" if cfn==dfn and cbl==dbl else " <PITCH>"
    print(f"b{cb}c{cc}   ({cf:4d} {cfn:4d} {cbl})       ({df:4d} {dfn:4d} {dbl})   dt={cf-df:+d}{fnok}{tag}")
