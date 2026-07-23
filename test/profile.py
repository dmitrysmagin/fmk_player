import collections
def load(p):
    d={}
    for ln in open(p):
        a=ln.split()
        if len(a)==3: d[(int(a[0]),int(a[1]))]=bytes.fromhex(a[2])
    return d
C=load("test/carpet_c.txt"); D=load("test/carpet_dro50.txt")
frames=sorted({f for(f,b) in C} & {f for(f,b) in D})
prof={}
for f in frames:
    for b in (0,1):
        c=C[(f,b)]; dr=D[(f,b)]
        for i in range(256):
            if c[i]!=dr[i]:
                k=(b,i); prof.setdefault(k,[0,collections.Counter()])
                prof[k][0]+=1; prof[k][1][(c[i],dr[i])]+=1
# registers mismatching on >90% of frames
N=len(frames)
rows=[(cnt,b,i,cnt2.most_common(1)[0]) for (b,i),(cnt,cnt2) in prof.items() if cnt>0.9*N]
rows.sort(reverse=True)
print(f"{N} frames; {len(rows)} regs mismatch >90% of frames")
for cnt,b,i,(pair,pc) in rows:
    print(f"  b{b} {i:02X}: {cnt}x  common C={pair[0]:02X} DRO={pair[1]:02X} ({pc}x)")
