import json
# pocket, depth, focus, natural, center, mix, output, caps for the 14 bands
# bands: 140 200 280 400 560 800 1.1k 1.6k 2.3k 3.2k 4.5k 6.3k 9k 12.5k
L=[("Soft Pocket","GENTLE",(6,4,3,7,5,10,8,[1,2,4,5,6,7,8,8,8,7,5,3,2,1])),
("Quiet Tuck","GENTLE",(5,3,3,8,5,10,8,[1,2,3,4,5,6,6,6,6,5,4,3,1,0])),
("Ballad Space","GENTLE",(5,4,3,9,5,10,8,[1,3,5,6,7,8,8,8,7,6,4,2,1,0])),
("Clean Lane","STANDARD",(7,6,4,6,6,10,8,[3,5,7,8,8,8,9,9,10,9,7,5,3,1])),
("Warm Hug","STANDARD",(6,5,3,6,5,10,8,[6,8,10,9,8,6,4,3,2,1,0,0,0,0])),
("Silk Air","STANDARD",(6,5,4,6,6,10,8,[0,0,1,2,3,4,5,7,9,10,10,9,8,6])),
("Spotlight","FOCUS",(8,8,5,5,7,10,8,[1,3,5,6,7,8,9,10,10,10,9,7,5,3])),
("Wide Mid Only","FOCUS",(7,6,4,6,10,10,8,[3,5,7,8,8,8,9,9,10,9,7,5,3,1])),
("Hard Rock Lane","HEAVY",(9,9,6,4,7,10,8,[4,6,8,9,10,10,10,10,10,10,9,8,6,4])),
("Max Pocket","HEAVY",(10,12,6,3,6,10,8,[6,8,10,10,10,10,10,10,10,10,10,9,8,6]))]
out=[]
for n,c,(po,de,fo,na,ce,mi,ou,caps) in L:
    v=dict(pocket=po,depth=de,focus=fo,natural=na,center=ce,mix=mi,output=ou,comp=1)
    for i,x in enumerate(caps): v['c%d'%i]=x
    out.append(dict(n=n,c=c,vals=v))
json.dump(out,open('uisrc/presets.json','w'),ensure_ascii=False)
