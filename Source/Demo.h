// Time-limited demo support (compiled only when DAIV_DEMO=1): 30 days from the first launch, then the plugin passes audio through untouched.
#pragma once
#ifndef DAIV_DEMO
 #define DAIV_DEMO 0
#endif
#if DAIV_DEMO
#include <juce_core/juce_core.h>
#include <atomic>
#include <vector>

namespace demo {
constexpr juce::int64 kTrialSec = 30LL * 86400LL;
static const char* const kUrl = "https://x.com/sh_mix_";

struct Trial {
    std::atomic<bool> expired { false };
    std::atomic<int> daysLeft { 30 };
    juce::int64 first = 0;
    std::atomic<juce::int64> last { 0 };

    static juce::int64 nowSec() { return juce::Time::currentTimeMillis() / 1000; }
    static juce::String sign(juce::int64 a, juce::int64 b) { return juce::String(juce::String("daiv-demo|" + juce::String(a) + "|" + juce::String(b)).hashCode64()); }
    static juce::String encode(juce::int64 a, juce::int64 b) { return juce::String(a) + "," + juce::String(b) + "," + sign(a, b); }
    static bool decode(const juce::String& t, juce::int64& a, juce::int64& b) {
        const auto p = juce::StringArray::fromTokens(t.trim(), ",", "");
        if (p.size() != 3) return false;
        a = p[0].getLargeIntValue(); b = p[1].getLargeIntValue();
        return a > 0 && b > 0 && p[2] == sign(a, b);
    }
    static juce::File file(const juce::String& product) {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("DAIV Soundworks").getChildFile(product).getChildFile("trial.dat");
    }
    static juce::String regKey(const juce::String& product) { return "HKEY_CURRENT_USER\\Software\\DAIV Soundworks\\" + product + "\\trial"; }

    void init(const juce::String& product) {
        const auto f = file(product);
        const bool hadFile = f.existsAsFile();
        juce::int64 a1 = 0, b1 = 0, a2 = 0, b2 = 0; bool ok1 = false, ok2 = false, hadReg = false;
        if (hadFile) ok1 = decode(f.loadFileAsString(), a1, b1);
       #if JUCE_WINDOWS
        { const auto r = juce::WindowsRegistry::getValue(regKey(product), {}); hadReg = r.isNotEmpty(); if (hadReg) ok2 = decode(r, a2, b2); }
       #endif
        const juce::int64 now = nowSec();
        if (!hadFile && !hadReg) { first = now; last = now; }                       // first launch ever
        else if (!ok1 && !ok2) { first = now - kTrialSec - 1; last = now; }         // the records were altered
        else {
            first = ok1 && ok2 ? std::min(a1, a2) : ok1 ? a1 : a2;
            last = std::max(now, std::max(ok1 ? b1 : 0, ok2 ? b2 : 0));              // a clock set backwards does not give time back
        }
        const auto rec = encode(first, last.load());
        f.getParentDirectory().createDirectory(); f.replaceWithText(rec);
       #if JUCE_WINDOWS
        juce::WindowsRegistry::setValue(regKey(product), rec);
       #endif
        tick();
    }
    void tick() {
        const juce::int64 now = std::max(nowSec(), last.load());
        last = now;
        const juce::int64 left = first + kTrialSec - now;
        expired = left <= 0;
        daysLeft = left <= 0 ? 0 : int((left + 86399) / 86400);
    }
};

// adds the DEMO bar (days left + contact button) to the page just before it is served
inline std::vector<std::byte> page(const char* html, int size) {
    static const char* js = R"JS(<script>(function(){const h=window.__JUCE__&&window.__JUCE__.backend,r=document.getElementById('root');if(!h||!r)return;
const bar=document.createElement('div');bar.style.cssText='position:absolute;left:50%;bottom:12px;transform:translateX(-50%);z-index:50;display:flex;align-items:center;gap:14px;padding:6px 6px 6px 18px;border-radius:22px;background:#231c16;color:#f4ecd8;font-size:14px;font-weight:600;letter-spacing:2px;white-space:nowrap;box-shadow:0 2px 8px rgba(0,0,0,.5)';
const t=document.createElement('span');const a=document.createElement('button');a.textContent='製品版のお問い合わせ ▶';
a.style.cssText='height:32px;padding:0 16px;border-radius:16px;border:0;background:#ffab45;color:#231c16;font-size:13px;font-weight:700;letter-spacing:1px;cursor:pointer';
a.onclick=()=>h.emitEvent('openUrl',{});bar.append(t,a);r.appendChild(bar);
const ov=document.createElement('div');ov.style.cssText='position:absolute;left:50%;top:44%;transform:translate(-50%,-50%);z-index:45;display:none;padding:22px 34px;border-radius:12px;background:rgba(168,50,32,.93);color:#fff4e0;font-size:22px;font-weight:700;letter-spacing:3px;text-align:center;line-height:1.7;pointer-events:none;box-shadow:0 6px 24px rgba(0,0,0,.6)';
ov.innerHTML='DEMO期間が終了しました<br><span style="font-size:14px;font-weight:500;letter-spacing:2px">効果は止まっています(音はそのまま通ります)</span>';r.appendChild(ov);
h.addEventListener('state',s=>{const d=s&&s.demo;if(!d)return;t.textContent=d.expired?'DEMO 期間終了':'DEMO 残り '+d.days+' 日';t.style.color=d.expired?'#ff9a85':'#ffab45';ov.style.display=d.expired?'block':'none';});})();</script></body>)JS";
    juce::String s = juce::String::fromUTF8(html, size);
    s = s.replaceFirstOccurrenceOf("</body>", juce::String::fromUTF8(js));
    const auto u = s.toRawUTF8(); const auto n = std::strlen(u);
    const auto* d = reinterpret_cast<const std::byte*>(u);
    return std::vector<std::byte>(d, d + n);
}
} // namespace demo
#endif
