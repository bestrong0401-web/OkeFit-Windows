// ---- presets (factory + user), undo
const press=(btn,on)=>btn.setAttribute('aria-pressed',!!on);
const FACTORY = /*FACTORY_JSON*/[];
const CATS = [...new Set(FACTORY.map(p => p.c))];
let user = [], curName = '', metaAt = 0, metaInit = false, listOpen = false, delArm = '';
const undoStack = [];
const snapshot = () => { const v = Object.assign({}, P); delete v.power; return v; };
const allPresets = () => FACTORY.concat(user.map(u => ({n:u.n, c:'USER', vals:u.vals, user:true})));
const findPreset = n => allPresets().find(p => p.n === n);
function setMany(vals){
  batching = true;
  for (const [k,v] of Object.entries(vals)) { if (P[k] === undefined || k === 'power') continue; if (Math.abs(P[k]-v) > 1e-9) set(k, v); }
  batching = false; draw();
}
function sendMeta(){ metaAt = performance.now(); send('meta', {presetName:curName}); }
const same = (a,b) => Math.abs(a-b) <= 1e-3 + 1e-4*Math.abs(b);
function differs(vals){ for (const k in vals) { if (k === 'power' || P[k] === undefined) continue; if (!same(P[k], vals[k])) return true; } return false; }
function applyPreset(p){
  undoStack.push({vals:snapshot(), name:curName}); if (undoStack.length > 20) undoStack.shift();
  curName = p.n; setMany(p.vals); sendMeta();
}
function undo(){ const u = undoStack.pop(); if (!u) return; curName = u.name; setMany(u.vals); sendMeta(); }
function step(dir){
  const l = allPresets(); if (!l.length) return;
  let i = l.findIndex(p => p.n === curName); i = i < 0 ? (dir > 0 ? 0 : l.length-1) : (i + dir + l.length) % l.length;
  applyPreset(l[i]);
}
function saveUsers(){ send('presetsSave', {text: JSON.stringify(user)}); }
function onUserPresets(e){ try { const a = JSON.parse(e.text); user = Array.isArray(a) ? a.filter(x => x && typeof x.n === 'string' && x.vals) : []; } catch(_) { user = []; } renderList(); draw(); }
function openPrompt(){
  promptOpen = true; closeList(); $('prompt').style.display = 'flex';
  const i = $('pn'); const cp = findPreset(curName); i.value = cp && cp.user ? curName : ''; setTimeout(() => { i.focus(); i.select(); }, 30);
}
function closePrompt(){ promptOpen = false; $('prompt').style.display = 'none'; send('releaseFocus', {}); }
function commitPrompt(){
  let n = $('pn').value.trim().slice(0, 32); if (!n) return;
  if (FACTORY.some(p => p.n.toLowerCase() === n.toLowerCase())) n += ' (User)';
  const e = {n, vals: snapshot()}, i = user.findIndex(u => u.n === n);
  if (i >= 0) user[i] = e; else user.push(e);
  curName = n; saveUsers(); sendMeta(); closePrompt(); renderList(); draw();
}
$('pOk').onclick = commitPrompt; $('pCancel').onclick = closePrompt;
$('pn').addEventListener('keydown', e => { e.stopPropagation(); if (e.key === 'Enter') commitPrompt(); if (e.key === 'Escape') closePrompt(); });
$('pSave').onclick = openPrompt; $('pUndo').onclick = undo; $('pPrev').onclick = () => step(-1); $('pNext').onclick = () => step(1);
function closeList(){ listOpen = false; delArm = ''; $('plist').style.display = 'none'; }
$('pName').onclick = () => { if (listOpen) { closeList(); return; } listOpen = true; renderList(); $('plist').style.display = 'block'; };
function renderList(){
  const L = $('plist'); L.textContent = '';
  const cats = CATS.concat(user.length ? ['USER'] : []);
  for (const c of cats) {
    el('div', L, {className:'cat', textContent:c});
    for (const p of allPresets().filter(p => p.c === c)) {
      const row = el('div', L, {className:'it'});
      const b = el('button', row, {className:'pick', textContent:p.n, onclick:() => { applyPreset(p); closeList(); }});
      b.setAttribute('aria-pressed', p.n === curName);
      if (p.user) { el('button', row, {className:'del', textContent: delArm === p.n ? '本当に削除' : '削除', onclick:() => {
        if (delArm !== p.n) { delArm = p.n; renderList(); return; }
        delArm = ''; user = user.filter(u => u.n !== p.n); saveUsers(); if (curName === p.n) { curName = ''; sendMeta(); } renderList(); draw(); } }); }
    }
  }
}
function presetUI(){
  const p = findPreset(curName), dirty = !!p && differs(p.vals);
  $('pName').textContent = (curName || 'INIT') + (dirty ? ' *' : '');
  $('pUndo').disabled = !undoStack.length;
}
