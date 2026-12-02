const {chromium}=require('playwright');
(async()=>{const b=await chromium.launch();const p=await b.newPage({viewport:{width:1200,height:980},deviceScaleFactor:1});const errs=[];p.on('pageerror',e=>errs.push(e.message));p.on('console',m=>{if(m.type()==='error')errs.push(m.text());});
await p.addInitScript(()=>{window.sent=[];window.HND={};window.__JUCE__={backend:{emitEvent:(n,d)=>window.sent.push([n,d]),addEventListener:(n,f)=>window.HND[n]=f}};});
await p.goto('file://'+process.cwd()+'/ui/index.html');
const ok=(c,m)=>console.log(c?'PASS':'FAIL',m);
const st=(extra={})=>p.evaluate(e=>{const mk=(c,w,a)=>Array.from({length:256},(_,i)=>a-((i-c)/w)**2*6);
  HND.state(Object.assign({sampleRate:48000,params:Object.assign({},P),sidechain:true,vocSpectrum:mk(150,40,-18),instSpectrum:mk(110,70,-22),outSpectrum:mk(110,70,-24),cut:[0,0,-.4,-1.2,-2.5,-3.6,-3,-4.2,-5.1,-3.8,-1.5,-.6,0,0],hit:[0,0,.1,.3,.5,.8,.7,.9,1,.8,.4,.1,0,0],voc:-20,inst:-18,delta:false,presetName:''},e));},extra);
await st({sidechain:false});await p.waitForTimeout(150);
ok(await p.evaluate(()=>$('noSc').style.display==='flex'&&$('delta').disabled),'no sidechain: guide shown, delta disabled');
await st();await p.waitForTimeout(700);
ok(await p.evaluate(()=>$('noSc').style.display==='none'&&!$('delta').disabled),'sidechain: guide hidden');
ok(await p.evaluate(()=>gVoc.getAttribute('d').length>50&&gInst.getAttribute('d').length>50&&gCut.getAttribute('d').length>50),'curves drawn');
ok(await p.evaluate(()=>+cols[8].getAttribute('opacity')>0.2&&+cols[0].getAttribute('opacity')<0.05),'collision columns follow hit');
ok(await p.evaluate(()=>nowTxt.textContent.includes('実際')),'actual cut readout');
ok(await p.evaluate(()=>KNOBS.length===7),'7 knobs, zone row gone');
// knob via wheel
await p.evaluate(()=>{window.sent.length=0});
await p.locator('#knobs .cap').nth(0).hover();await p.mouse.wheel(0,-100);await p.waitForTimeout(50);
ok(await p.evaluate(()=>P.pocket>6&&sent.some(s=>s[0]==='param'&&s[1].id==='pocket')),'wheel changes POCKET and sends param');
// drag depth
const c=await p.locator('#knobs .cap').nth(1).boundingBox();await p.mouse.move(c.x+c.width/2,c.y+c.height/2);await p.mouse.down();await p.mouse.move(c.x+c.width/2,c.y+c.height/2-60,{steps:5});await p.mouse.up();
ok(await p.evaluate(()=>P.depth>6&&P.depth<=12),'drag changes DEPTH within 0..12');
// presets
await p.click('#pName');ok(await p.evaluate(()=>$('plist').querySelectorAll('.pick').length===10),'10 presets listed');
await p.locator('#plist .pick').nth(6).click();await p.waitForTimeout(80);
ok(await p.evaluate(()=>curName==='Spotlight'&&P.pocket===8&&P.depth===8&&P.c7===10&&$('pName').textContent==='Spotlight'),'apply Spotlight');
await p.evaluate(()=>set('focus',9));await p.waitForTimeout(40);ok(await p.evaluate(()=>$('pName').textContent==='Spotlight *'),'star after edit');
await p.click('#pUndo');await p.waitForTimeout(80);ok(await p.evaluate(()=>curName===''&&P.pocket!==8),'undo');
await p.click('#pNext');await p.waitForTimeout(50);ok(await p.evaluate(()=>curName==='Soft Pocket'),'next -> first preset');
await p.evaluate(()=>set('c3',0));
await p.click('#pSave');await p.waitForTimeout(100);await p.keyboard.type('My Fit');await p.keyboard.press('Enter');await p.waitForTimeout(100);
ok(await p.evaluate(()=>curName==='My Fit'&&user.length===1&&sent.some(s=>s[0]==='presetsSave')),'user preset saved');
await p.click('#pName');await p.locator('#plist .del').click();await p.locator('#plist .del').click();ok(await p.evaluate(()=>user.length===0),'two-click delete');
await p.evaluate(()=>closeList());
// space typed in name box
await p.evaluate(()=>{sent.length=0});await p.click('#pSave');await p.waitForTimeout(100);await p.keyboard.type('a b');
ok(await p.evaluate(()=>$('pn').value==='a b'&&!sent.some(s=>s[0]==='space')),'space types in name box');await p.keyboard.press('Escape');
// strip editing
await p.evaluate(()=>{sent.length=0;P.depth=6;});
const sb=await p.locator('#svg').boundingBox();const k=sb.width/1032;
const dp=await p.evaluate(()=>[dotX(8),dotY(8)]);
await p.mouse.move(sb.x+dp[0]*k,sb.y+dp[1]*k);await p.mouse.down();await p.mouse.move(sb.x+dp[0]*k,sb.y+(dp[1]-40)*k,{steps:4});await p.mouse.up();
ok(await p.evaluate(()=>P.c8<10&&sent.some(s=>s[0]==='param'&&s[1].id==='c8'&&s[1].op==='begin')&&sent.some(s=>s[1].op==='end')),'drag a dot up lowers the cap, with a gesture');
await p.mouse.dblclick(sb.x+dp[0]*k,sb.y+(await p.evaluate(()=>dotY(8)))*k);await p.waitForTimeout(50);
ok(await p.evaluate(()=>P.c8===DEFCAP[8]),'double-click resets the dot');
await p.evaluate(()=>{sent.length=0;});
await p.mouse.move(sb.x+30*k,sb.y+480*k);await p.mouse.down();await p.mouse.move(sb.x+400*k,sb.y+380*k,{steps:12});await p.mouse.up();
ok(await p.evaluate(()=>new Set(sent.filter(s=>s[1].op==='set'&&/^c\d+$/.test(s[1].id)).map(s=>s[1].id)).size>=3),'dragging in empty strip paints several bands');
await p.mouse.click(sb.x+dp[0]*k,sb.y+450*k,{button:'right'});await p.waitForTimeout(40);
ok(await p.evaluate(()=>delta===true&&deltaBand===8&&sent.some(s=>s[0]==='monitor'&&s[1].band===8)),'right-click solos one band for delta');
await p.mouse.click(sb.x+dp[0]*k,sb.y+450*k,{button:'right'});ok(await p.evaluate(()=>delta===false&&deltaBand===-1),'right-click again turns it off');
await p.click('#comp');ok(await p.evaluate(()=>P.comp===0),'comp toggles');await p.click('#comp');
// delta + power
await p.click('#delta');ok(await p.evaluate(()=>sent.some(s=>s[0]==='monitor'&&s[1].delta===true)),'delta sends monitor');
await p.click('#power');ok(await p.evaluate(()=>P.power===0),'power toggles');await p.click('#power');
await p.evaluate(()=>applyPreset(FACTORY[3]));await p.waitForTimeout(800);
await p.screenshot({path:'../oke_main.png'});
console.log('errors',errs);await b.close();})();
