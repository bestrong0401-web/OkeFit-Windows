import json
S='/tmp/claude-0/-home-claude/725bd1a4-bd3e-56b1-a769-a338b7cec4dc/scratchpad/'
R=S+'OkeFit/'
T=open(R+'uisrc/index.tpl.html',encoding='utf-8').read()
pb=open(R+'uisrc/presetblock.js',encoding='utf-8').read().replace('/*FACTORY_JSON*/[]',json.dumps(json.load(open(R+'uisrc/presets.json',encoding='utf-8')),ensure_ascii=False,separators=(',',':')))
for a,b in [('/*PRESETBLOCK*/',pb),('<!--LOGO_HEADER-->',open(S+'logo/okehdr_ui.svg').read()),('<!--LOGO_MAKER-->',open(S+'logo/mk_ui.svg').read())]:
    assert T.count(a)==1,a; T=T.replace(a,b)
open(R+'ui/index.html','w',encoding='utf-8').write(T);print(len(T))
