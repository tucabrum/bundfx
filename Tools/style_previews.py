"""Gera mockups (HTML) da tela do Timbre em 4 estilos visuais, para escolher antes de mexer na interface.
Uso: python style_previews.py <pasta_saida>   -> escreve 1-premium.html ... 4-vintage.html
As imagens sao feitas depois com o Edge em modo headless."""
import math, sys, pathlib

out = pathlib.Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)

# Preset de exemplo: 10 Jangle Clean, com os 10 blocos planejados (Pitch e Wah novos)
BLOCKS = [  # nome, subtitulo, cor, ligado
    ("Pitch", "Octave -1", "#4fd1c5", False),
    ("Comp", "Sustain 3.5", "#6f8dff", True),
    ("Wah", "Envelope", "#b4e05a", False),
    ("Drive", "Overdrive", "#f5a623", False),
    ("Amp", "Clean", "#e5533d", True),
    ("Cab", "1x12 Open", "#9b8cff", True),
    ("EQ", "Hi +3.5", "#d2d65c", True),
    ("Mod", "Chorus 0.5 Hz", "#e36fb4", True),
    ("Delay", "Digital 340 ms", "#3fb6e0", True),
    ("Reverb", "Plate 1.6 s", "#3ecf8e", True),
]
SELECTED = "Amp"
KNOBS = [("Gain", 3.5), ("Bass", 4.0), ("Mid", 5.0), ("Treble", 7.0), ("Presence", 6.5), ("Master", 4.5)]

def ang(v):  # 0..10 -> graus (0 = para cima)
    return -135 + 27 * v

def polar(cx, cy, r, deg):
    a = math.radians(deg - 90)
    return cx + r * math.cos(a), cy + r * math.sin(a)

def arc(cx, cy, r, a0, a1):
    x0, y0 = polar(cx, cy, r, a0); x1, y1 = polar(cx, cy, r, a1)
    large = 1 if (a1 - a0) > 180 else 0
    return f"M{x0:.1f},{y0:.1f} A{r},{r} 0 {large} 1 {x1:.1f},{y1:.1f}"

# ---------------------------------------------------------------- knobs
def knob_premium(v, col="#e5533d", s=96):
    c = s / 2; a = ang(v); px, py = polar(c, c, s * 0.27, a)
    return f'''<svg width="{s}" height="{s}"><defs>
<radialGradient id="cap" cx="40%" cy="32%" r="75%"><stop offset="0" stop-color="#5a606b"/><stop offset=".45" stop-color="#2c3037"/><stop offset="1" stop-color="#15171b"/></radialGradient>
<filter id="glow" x="-50%" y="-50%" width="200%" height="200%"><feGaussianBlur stdDeviation="2.5"/></filter></defs>
<path d="{arc(c,c,s*.44,-135,135)}" stroke="#2a2d33" stroke-width="5" fill="none" stroke-linecap="round"/>
<path d="{arc(c,c,s*.44,-135,a)}" stroke="{col}" stroke-width="5" fill="none" stroke-linecap="round" filter="url(#glow)" opacity=".8"/>
<path d="{arc(c,c,s*.44,-135,a)}" stroke="{col}" stroke-width="4" fill="none" stroke-linecap="round"/>
<circle cx="{c}" cy="{c+3}" r="{s*.34}" fill="#000" opacity=".45"/>
<circle cx="{c}" cy="{c}" r="{s*.34}" fill="url(#cap)" stroke="#4a4f58" stroke-width="1"/>
<circle cx="{c}" cy="{c}" r="{s*.25}" fill="none" stroke="#ffffff10" stroke-width="1"/>
<line x1="{c}" y1="{c}" x2="{px:.1f}" y2="{py:.1f}" stroke="#f4f4f4" stroke-width="3.5" stroke-linecap="round"/></svg>'''

def knob_pedal(v, s=88):
    c = s / 2; a = ang(v); px, py = polar(c, c, s * 0.36, a)
    ticks = "".join(f'<line x1="{polar(c,c,s*.47,t)[0]:.1f}" y1="{polar(c,c,s*.47,t)[1]:.1f}" x2="{polar(c,c,s*.42,t)[0]:.1f}" y2="{polar(c,c,s*.42,t)[1]:.1f}" stroke="#fff" stroke-width="2"/>' for t in range(-135, 136, 27))
    return f'''<svg width="{s}" height="{s}"><defs><radialGradient id="kp" cx="45%" cy="35%" r="70%"><stop offset="0" stop-color="#4b4b4b"/><stop offset="1" stop-color="#0c0c0c"/></radialGradient></defs>{ticks}
<circle cx="{c}" cy="{c+3}" r="{s*.38}" fill="#000" opacity=".5"/>
<circle cx="{c}" cy="{c}" r="{s*.38}" fill="url(#kp)" stroke="#000" stroke-width="2"/>
<circle cx="{c}" cy="{c}" r="{s*.29}" fill="#1b1b1b" stroke="#3a3a3a"/>
<line x1="{polar(c,c,s*.1,a)[0]:.1f}" y1="{polar(c,c,s*.1,a)[1]:.1f}" x2="{px:.1f}" y2="{py:.1f}" stroke="#fff" stroke-width="3.5" stroke-linecap="round"/></svg>'''

def knob_neon(v, col="#ff3cac", s=96):
    c = s / 2; a = ang(v); px, py = polar(c, c, s * 0.3, a)
    segs = "".join(f'<path d="{arc(c,c,s*.43,t,t+9)}" stroke="{col if t < a else "#2b1f45"}" stroke-width="6" fill="none" {"filter=\"url(#ng)\"" if t < a else ""}/>' for t in range(-135, 135, 13))
    return f'''<svg width="{s}" height="{s}"><defs><filter id="ng" x="-50%" y="-50%" width="200%" height="200%"><feGaussianBlur stdDeviation="1.6" result="b"/><feMerge><feMergeNode in="b"/><feMergeNode in="SourceGraphic"/></feMerge></filter></defs>{segs}
<circle cx="{c}" cy="{c}" r="{s*.31}" fill="#120a24" stroke="#00e5ff" stroke-width="1.5" filter="url(#ng)"/>
<line x1="{c}" y1="{c}" x2="{px:.1f}" y2="{py:.1f}" stroke="#00e5ff" stroke-width="3" stroke-linecap="round" filter="url(#ng)"/></svg>'''

def knob_vintage(v, s=132):
    c = s / 2; a = ang(v)
    nums = "".join(f'<text x="{polar(c,c,s*.46,ang(i))[0]:.1f}" y="{polar(c,c,s*.46,ang(i))[1]+3.5:.1f}" font-size="11" text-anchor="middle" fill="#3b2a1a" font-family="Georgia">{i}</text>' for i in range(0, 11))
    # chicken head: ponteiro alongado
    tip = polar(c, c, s * 0.33, a); tail = polar(c, c, s * 0.17, a + 180)
    l = polar(c, c, s * 0.13, a - 90); r = polar(c, c, s * 0.13, a + 90)
    head = f'M{tip[0]:.1f},{tip[1]:.1f} Q{l[0]:.1f},{l[1]:.1f} {tail[0]:.1f},{tail[1]:.1f} Q{r[0]:.1f},{r[1]:.1f} {tip[0]:.1f},{tip[1]:.1f}Z'
    line_end = polar(c, c, s * 0.29, a)
    return f'''<svg width="{s}" height="{s}"><defs><radialGradient id="ch" cx="40%" cy="30%" r="80%"><stop offset="0" stop-color="#4a3f36"/><stop offset="1" stop-color="#0e0b09"/></radialGradient></defs>{nums}
<circle cx="{c}" cy="{c+2}" r="{s*.2}" fill="#000" opacity=".35"/>
<path d="{head}" fill="url(#ch)" stroke="#000" stroke-width="1" transform="translate(0,2)" opacity=".35"/>
<circle cx="{c}" cy="{c}" r="{s*.19}" fill="url(#ch)" stroke="#000"/>
<path d="{head}" fill="url(#ch)" stroke="#000" stroke-width="1"/>
<line x1="{c}" y1="{c}" x2="{line_end[0]:.1f}" y2="{line_end[1]:.1f}" stroke="#f3ead2" stroke-width="2.5" stroke-linecap="round"/></svg>'''

def vu(label, v, w=76, h=140):
    # medidor VU analogico com ponteiro; v 0..1
    cx, cy, r = w / 2, h * 0.74, w * 0.58
    ticks = ""
    for i in range(11):
        t = -50 + i * 10
        p0 = polar(cx, cy, r, t); p1 = polar(cx, cy, r * (0.82 if i % 5 == 0 else 0.88), t)
        ticks += f'<line x1="{p0[0]:.1f}" y1="{p0[1]:.1f}" x2="{p1[0]:.1f}" y2="{p1[1]:.1f}" stroke="{"#b3261e" if t > 25 else "#2b1d10"}" stroke-width="1.2"/>'
    na = -50 + 100 * v; tip = polar(cx, cy, r * 0.98, na)
    return f'''<svg width="{w}" height="{h}"><rect x="1" y="1" width="{w-2}" height="{h-2}" rx="6" fill="#f2e3b6" stroke="#6b4b22" stroke-width="2"/>
<rect x="5" y="5" width="{w-10}" height="{h-10}" rx="4" fill="url(#vuglow)" opacity=".5"/>
<path d="{arc(cx,cy,r,-50,25)}" stroke="#2b1d10" stroke-width="1" fill="none"/><path d="{arc(cx,cy,r,25,50)}" stroke="#b3261e" stroke-width="3" fill="none"/>{ticks}
<text x="{cx}" y="{h*0.6}" font-size="12" text-anchor="middle" fill="#2b1d10" font-family="Georgia" font-style="italic">VU</text>
<line x1="{cx}" y1="{cy}" x2="{tip[0]:.1f}" y2="{tip[1]:.1f}" stroke="#111" stroke-width="1.4"/><circle cx="{cx}" cy="{cy}" r="4" fill="#2b1d10"/>
<text x="{cx}" y="{h-8}" font-size="9" text-anchor="middle" fill="#6b4b22" font-family="Bahnschrift" letter-spacing="1.5">{label}</text></svg>'''

# ---------------------------------------------------------------- estrutura comum
def topbar(extra=""):
    return f'''<div class="top">
<div class="logo">{"<span class=dots></span>" if extra != "vintage" else ""}TIMBRE</div>
<div class="grp"><button class="sq">&lsaquo;</button><div class="combo">10 Jangle Clean<span>&#9662;</span></div><button class="sq">&rsaquo;</button>
<button>Save</button><button>Save as</button><button>Delete</button></div>
<div class="grp"><button>&#8630; Undo</button><button>&#8631; Redo</button><div class="ab"><span class="on">A</span><span>B</span></div></div>
<div class="grp right"><button>Tuner</button><button class="rec">&#9679; Record</button><button>Audio</button></div></div>'''

def looper():
    return '''<div class="looper"><div class="ltitle">LOOPER</div>
<button class="lrec">&#9679; Rec</button><button class="lon">&#9654; Play</button><button>&#9632; Stop</button><button>&#8630; Undo</button><button>Clear</button>
<div class="lbar"><div class="lfill"></div></div><div class="ltime">0:07 / 0:16</div><div class="llvl">Level 0 dB</div></div>'''

def status():
    return '<div class="status">ASIO &nbsp;|&nbsp; ME-80 &nbsp;|&nbsp; 48.0 kHz &nbsp;|&nbsp; buffer 64 &nbsp;|&nbsp; latency ~4.2 ms &nbsp;|&nbsp; CPU 7%</div>'

def page(title, css, chain_html, panel_html):
    return f'''<!DOCTYPE html><html><head><meta charset="utf-8"><title>{title}</title><style>
*{{box-sizing:border-box;margin:0;padding:0}} html,body{{width:1322px;height:812px;overflow:hidden}}
button{{font:inherit;cursor:default}}
.top{{height:76px;display:flex;align-items:center;gap:18px;padding:0 20px}} .grp{{display:flex;gap:8px;align-items:center}} .right{{margin-left:auto}}
.logo{{font-size:22px;letter-spacing:2px;width:120px;position:relative}}
.combo{{width:220px;height:36px;display:flex;align-items:center;justify-content:space-between;padding:0 12px}}
.top button{{height:36px;padding:0 13px;white-space:nowrap}} .sq{{width:34px;padding:0!important}}
.ab{{display:flex;height:36px}} .ab span{{width:34px;display:flex;align-items:center;justify-content:center}}
.chain{{height:196px;display:flex;align-items:center;gap:12px;padding:0 20px;position:relative}}
.io{{width:80px;height:154px;display:flex;flex-direction:column;align-items:center;justify-content:space-between;padding:10px 0}}
.blk{{width:99px;height:154px;position:relative}}
.panel{{position:absolute;left:18px;right:18px;top:282px;height:400px}}
.looper{{position:absolute;left:18px;right:18px;top:692px;height:54px;display:flex;align-items:center;gap:10px;padding:0 16px}}
.looper button{{height:32px;padding:0 14px}} .lbar{{flex:1;height:10px;margin-left:10px}} .lfill{{width:44%;height:100%}}
.ltitle{{width:80px;letter-spacing:2px;font-size:13px}} .ltime,.llvl{{font-size:13px;width:110px;text-align:right}}
.status{{position:absolute;left:0;right:0;bottom:0;height:30px;display:flex;align-items:center;padding:0 20px;font-size:12px}}
.knobs{{position:absolute;left:0;right:0;top:120px;display:flex;justify-content:center;gap:34px}}
.knob{{display:flex;flex-direction:column;align-items:center;gap:6px;width:112px}}
{css}</style></head><body>{topbar(title)}{chain_html}{panel_html}{looper()}{status()}</body></html>'''

# ---------------------------------------------------------------- 1. premium escuro
def premium():
    css = '''body{background:radial-gradient(ellipse at 50% -10%,#262a31 0%,#121418 60%,#0d0e11 100%);color:#e9eaec;font-family:"Segoe UI"}
.logo{font-family:Bahnschrift;font-weight:700}.dots{position:absolute;top:-8px;left:0;width:60px;height:5px;background:linear-gradient(90deg,#4fd1c5,#6f8dff,#e5533d,#f5a623,#3ecf8e);border-radius:3px;box-shadow:0 0 8px #6f8dff88}
.top button,.combo,.ab{background:linear-gradient(#2a2e35,#1f2228);border:1px solid #363b44;border-radius:8px;color:#e9eaec;box-shadow:inset 0 1px 0 #ffffff12,0 2px 6px #0007}
.ab{overflow:hidden}.ab .on{background:#e5533d;color:#fff;box-shadow:0 0 12px #e5533d}
.rec{color:#ff6b5b!important}.combo span{color:#8a8f99}
.chain::before{content:"";position:absolute;left:60px;right:60px;top:50%;height:2px;background:linear-gradient(90deg,#4fd1c5,#6f8dff,#e5533d,#9b8cff,#e36fb4,#3fb6e0,#3ecf8e);box-shadow:0 0 10px #6f8dffaa;opacity:.55}
.io,.blk{background:linear-gradient(160deg,#2a2e35,#1a1c21);border:1px solid #34383f;border-radius:12px;box-shadow:0 8px 20px #0008,inset 0 1px 0 #ffffff14;z-index:1}
.io{font-size:10px;letter-spacing:1.5px;color:#9aa0aa}.meter{width:8px;flex:1;margin:8px 0;border-radius:4px;background:#111;overflow:hidden;display:flex;align-items:flex-end}
.meter div{width:100%;height:55%;background:linear-gradient(0deg,#3ecf8e,#d2d65c,#e5533d);box-shadow:0 0 8px #3ecf8e}
.blk .bar{position:absolute;left:10px;right:10px;top:0;height:3px;border-radius:2px}
.blk .nm{position:absolute;left:12px;top:16px;font-weight:700;font-size:16px}.blk .sub{position:absolute;left:12px;top:42px;right:6px;font-size:12px;color:#9aa0aa}
.blk .led{position:absolute;right:11px;top:18px;width:13px;height:13px;border-radius:50%;border:1.5px solid #555}
.blk.off{opacity:.55}.blk.off .nm{color:#8a8f99}.blk .by{position:absolute;left:12px;bottom:26px;font-size:10px;letter-spacing:1.5px;color:#6c717a}
.blk.sel{border-color:var(--c);box-shadow:0 0 0 1px var(--c),0 0 26px color-mix(in srgb,var(--c) 45%,transparent)}
.panel{background:linear-gradient(170deg,#22252b,#17191d);border:1px solid #30343b;border-radius:16px;box-shadow:0 14px 40px #0009}
.ph{position:absolute;left:26px;top:24px;font-size:24px;font-weight:700;display:flex;gap:12px;align-items:center}.ph i{width:12px;height:12px;border-radius:50%;background:#e5533d;box-shadow:0 0 12px #e5533d}
.pc{position:absolute;right:130px;top:24px;width:170px;height:34px;background:#1b1d22;border:1px solid #363b44;border-radius:8px;padding:6px 12px;font-size:14px}
.pon{position:absolute;right:24px;top:24px;width:96px;height:34px;border-radius:8px;background:linear-gradient(#f0644e,#c9412c);box-shadow:0 0 16px #e5533d88;text-align:center;line-height:34px;font-weight:600}
.knob .l{color:#aab0ba;font-size:14px}.knob .v{font-weight:700;font-size:15px}
.hint{position:absolute;left:26px;bottom:16px;font-size:12px;color:#6c717a}
.looper{background:linear-gradient(#1f2227,#17191d);border:1px solid #30343b;border-radius:12px}
.looper button{background:#262a31;border:1px solid #393e47;border-radius:7px;color:#e9eaec}.lrec{color:#ff6b5b!important}.lon{background:#3ecf8e!important;color:#08120d!important;box-shadow:0 0 12px #3ecf8e88}
.lbar{background:#111;border-radius:5px;overflow:hidden}.lfill{background:linear-gradient(90deg,#3ecf8e,#3fb6e0);box-shadow:0 0 10px #3ecf8e}
.ltitle{color:#8a8f99}.ltime,.llvl{color:#aab0ba}.status{color:#6c717a;background:#0d0e11;border-top:1px solid #23262b}'''
    chain = '<div class="chain"><div class="io">INPUT<div class="meter"><div></div></div>gate open</div>'
    for n, s, c, on in BLOCKS:
        cls = "blk" + ("" if on else " off") + (" sel" if n == SELECTED else "")
        led = f'background:{c};border-color:{c};box-shadow:0 0 10px {c}' if on else ''
        chain += f'<div class="{cls}" style="--c:{c}"><div class="bar" style="background:{c if on else "#3a3e45"};{"box-shadow:0 0 8px "+c if on else ""}"></div><div class="nm">{n}</div><div class="sub">{s}</div><div class="led" style="{led}"></div>{"<div class=by>BYPASS</div>" if not on else ""}</div>'
    chain += '<div class="io">OUTPUT<div class="meter"><div style="height:62%"></div></div>-12 dB</div></div>'
    panel = '<div class="panel"><div class="ph"><i></i>Amp</div><div class="pc">Clean &#9662;</div><div class="pon">On</div><div class="knobs">'
    panel += "".join(f'<div class="knob"><div class="l">{l}</div>{knob_premium(v)}<div class="v">{v:.1f}</div></div>' for l, v in KNOBS)
    panel += '</div><div class="hint">Master also drives the power amp (with sag).</div></div>'
    return page("premium", css, chain, panel)

# ---------------------------------------------------------------- 2. pedaleira realista
def pedal():
    css = '''body{background:#1c1c1c;background-image:radial-gradient(#2b2b2b 1px,transparent 1.4px),radial-gradient(#141414 1px,transparent 1.4px);background-size:7px 7px,7px 7px;background-position:0 0,3px 3px;color:#eee;font-family:Bahnschrift}
.top{background:linear-gradient(#3a3a3a,#232323);border-bottom:3px solid #111;box-shadow:0 4px 12px #000a}
.logo{font-family:Bahnschrift;font-stretch:condensed;font-weight:600;font-size:28px;letter-spacing:4px;color:#f2f2f2;text-shadow:0 2px 0 #000}
.top button,.combo,.ab{background:linear-gradient(#5a5a5a,#2e2e2e);border:1px solid #111;border-radius:4px;color:#f0f0f0;box-shadow:inset 0 1px 0 #ffffff30,0 2px 3px #000}
.combo{background:#0f150f;color:#7dff6a;font-family:Consolas;font-size:14px;box-shadow:inset 0 2px 6px #000}
.ab .on{background:#c22;color:#fff}.rec{color:#ff7a6a!important}
.chain{height:206px}
.io{background:linear-gradient(#4a4a4a,#2a2a2a);border:2px solid #111;border-radius:6px;font-size:10px;letter-spacing:1px;box-shadow:0 6px 10px #000c}
.leds{display:flex;flex-direction:column-reverse;gap:3px;flex:1;margin:8px 0;justify-content:flex-start}.leds i{width:16px;height:6px;border-radius:1px;background:#2a2a2a}
.blk{border-radius:10px;border:2px solid #0006;box-shadow:inset 0 2px 0 #ffffff55,inset 0 -6px 12px #0005,0 10px 14px #000c;background:var(--c)}
.blk::after{content:"";position:absolute;inset:0;border-radius:8px;background:linear-gradient(120deg,#ffffff38,transparent 40%,#0000002a)}
.blk .mk{position:absolute;top:12px;left:0;right:0;display:flex;justify-content:space-around}
.blk .mk i{width:22px;height:22px;border-radius:50%;background:radial-gradient(circle at 40% 35%,#555,#0b0b0b);box-shadow:0 2px 3px #000a;position:relative}
.blk .mk i::after{content:"";position:absolute;left:10px;top:2px;width:2px;height:8px;background:#fff}
.blk .led{position:absolute;left:50%;top:46px;margin-left:-5px;width:10px;height:10px;border-radius:50%;background:#400;border:1px solid #000}
.blk.on .led{background:#ff2a1a;box-shadow:0 0 10px #ff2a1a,0 0 4px #fff}
.blk .nm{position:absolute;left:0;right:0;top:62px;text-align:center;font-family:Bahnschrift;font-stretch:condensed;font-weight:600;font-size:18px;color:#111;letter-spacing:1px;text-transform:uppercase}
.blk .sub{position:absolute;left:0;right:0;top:84px;text-align:center;font-size:10px;color:#1118}
.blk .fs{position:absolute;left:50%;bottom:12px;margin-left:-17px;width:34px;height:34px;border-radius:50%;background:radial-gradient(circle at 40% 35%,#f4f4f4,#9a9a9a 60%,#555);border:2px solid #333;box-shadow:0 3px 4px #000b}
.blk.off{filter:saturate(.55) brightness(.75)}.blk.sel{outline:3px solid #fff;outline-offset:4px}
.cable{position:absolute;top:50%;height:8px;width:20px;margin-top:-30px;background:linear-gradient(#333,#000);border-radius:4px;z-index:0}
.panel{background:var(--c);border-radius:14px;border:3px solid #0007;box-shadow:inset 0 3px 0 #ffffff55,inset 0 -12px 30px #0006,0 16px 30px #000c}
.panel::after{content:"";position:absolute;inset:0;border-radius:12px;background:linear-gradient(115deg,#ffffff30,transparent 35%,#00000030);pointer-events:none}
.ph{position:absolute;left:30px;top:20px;font-family:Bahnschrift;font-stretch:condensed;font-weight:600;font-size:40px;color:#111;letter-spacing:3px}
.ph small{display:block;font-size:13px;letter-spacing:2px;color:#111a;font-family:Bahnschrift}
.pc{position:absolute;right:150px;top:30px;padding:6px 14px;background:#111;color:#eee;border-radius:4px;font-size:14px}
.pon{position:absolute;right:30px;top:20px;width:58px;height:58px;border-radius:50%;background:radial-gradient(circle at 40% 35%,#fafafa,#999 60%,#555);border:3px solid #333;box-shadow:0 4px 6px #000a}
.knob .l{font-family:Bahnschrift;font-stretch:condensed;font-weight:600;font-size:16px;letter-spacing:2px;color:#111;text-transform:uppercase}.knob .v{font-size:13px;color:#111b}
.hint{position:absolute;left:30px;bottom:14px;font-size:12px;color:#111a}
.looper{background:linear-gradient(#3e3e3e,#252525);border:2px solid #111;border-radius:8px;box-shadow:0 6px 12px #000b}
.looper button{background:linear-gradient(#5a5a5a,#2e2e2e);border:1px solid #111;border-radius:4px;color:#eee}.lrec{color:#ff7a6a!important}.lon{color:#7dff6a!important}
.lbar{background:#0f150f;border-radius:2px;box-shadow:inset 0 2px 4px #000}.lfill{background:repeating-linear-gradient(90deg,#7dff6a 0 6px,transparent 6px 8px)}
.ltitle{font-family:Bahnschrift;font-stretch:condensed;font-weight:600;font-size:16px}.ltime{font-family:Consolas;color:#7dff6a}
.status{background:#111;color:#888;font-size:12px}'''
    def leds(n):
        cols = ["#2ecc40"] * 7 + ["#ffdc00"] * 2 + ["#ff4136"]
        return "".join(f'<i style="background:{cols[i]};box-shadow:0 0 5px {cols[i]}"></i>' if i < n else '<i></i>' for i in range(10))
    chain = '<div class="chain"><div class="io">INPUT<div class="leds">' + leds(6) + '</div>GATE</div>'
    for n, s, c, on in BLOCKS:
        cls = "blk" + (" on" if on else " off") + (" sel" if n == SELECTED else "")
        chain += f'<div class="{cls}" style="--c:{c}"><div class="mk"><i></i><i></i></div><div class="led"></div><div class="nm">{n}</div><div class="sub">{s}</div><div class="fs"></div></div>'
    chain += '<div class="io">OUTPUT<div class="leds">' + leds(7) + '</div>-12 dB</div></div>'
    panel = '<div class="panel" style="--c:#e5533d"><div class="ph">AMP<small>CLEAN CHANNEL</small></div><div class="pc">Clean &#9662;</div><div class="pon"></div><div class="knobs">'
    panel += "".join(f'<div class="knob"><div class="l">{l}</div>{knob_pedal(v)}<div class="v">{v:.1f}</div></div>' for l, v in KNOBS)
    panel += '</div><div class="hint">Master also drives the power amp (with sag).</div></div>'
    return page("pedal", css, chain, panel)

# ---------------------------------------------------------------- 3. neon / synthwave
def neon():
    css = '''body{background:#07030f;color:#f3e9ff;font-family:Bahnschrift;
background-image:linear-gradient(180deg,transparent 60%,#ff3cac22 100%),linear-gradient(#ff3cac18 1px,transparent 1px),linear-gradient(90deg,#00e5ff14 1px,transparent 1px);background-size:100% 100%,40px 40px,40px 40px}
.logo{font-family:Bahnschrift;font-weight:600;font-size:26px;letter-spacing:6px;color:#fff;text-shadow:0 0 6px #ff3cac,0 0 18px #ff3cac,0 0 30px #784ba0}
.top button,.combo,.ab{background:#0f0820cc;border:1.5px solid #00e5ff;border-radius:6px;color:#bff8ff;box-shadow:0 0 8px #00e5ff66,inset 0 0 8px #00e5ff22;text-shadow:0 0 6px #00e5ff}
.combo{border-color:#ff3cac;color:#ffd1ee;box-shadow:0 0 10px #ff3cac77;text-shadow:0 0 6px #ff3cac}
.ab .on{background:#ff3cac;color:#fff}.rec{border-color:#ff3c5a!important;color:#ffb3c0!important;box-shadow:0 0 10px #ff3c5a88!important}
.io{border:1.5px solid #7a5cff;border-radius:10px;background:#0f0820;font-size:10px;letter-spacing:2px;color:#c9b8ff;box-shadow:0 0 12px #7a5cff55}
.nm2{flex:1;width:10px;margin:6px 0;overflow:hidden;display:flex;flex-direction:column-reverse;gap:2px}.nm2 i{height:6px;border-radius:2px;background:#21153d}
.blk{border:1.5px solid var(--c);border-radius:10px;background:#0d0719e6;box-shadow:0 0 14px color-mix(in srgb,var(--c) 60%,transparent),inset 0 0 18px color-mix(in srgb,var(--c) 22%,transparent)}
.blk .nm{position:absolute;left:12px;top:16px;font-size:17px;font-family:Bahnschrift;font-weight:600;color:#fff;text-shadow:0 0 8px var(--c)}
.blk .sub{position:absolute;left:12px;top:42px;right:4px;font-size:11px;color:color-mix(in srgb,var(--c) 70%,white)}
.blk .led{position:absolute;right:11px;top:19px;width:11px;height:11px;border-radius:50%;background:var(--c);box-shadow:0 0 8px var(--c),0 0 16px var(--c)}
.blk.off{border-color:#3a2a5c;box-shadow:none}.blk.off .nm{color:#6f5f95;text-shadow:none}.blk.off .sub{color:#4f4370}.blk.off .led{background:#2a1f44;box-shadow:none}
.blk .by{position:absolute;left:12px;bottom:24px;font-size:10px;letter-spacing:2px;color:#4f4370}
.blk.sel{box-shadow:0 0 6px var(--c),0 0 24px var(--c),0 0 48px color-mix(in srgb,var(--c) 50%,transparent),inset 0 0 22px color-mix(in srgb,var(--c) 35%,transparent)}
.chain::before{content:"";position:absolute;left:60px;right:60px;top:50%;height:2px;background:linear-gradient(90deg,#00e5ff,#ff3cac);box-shadow:0 0 10px #ff3cac}
.panel{border:1.5px solid #ff3cac;border-radius:14px;background:linear-gradient(180deg,#140a28f0,#0a0517f0);box-shadow:0 0 22px #ff3cac55,inset 0 0 40px #7a5cff22}
.ph{position:absolute;left:28px;top:22px;font-size:30px;letter-spacing:4px;font-family:Bahnschrift;font-weight:600;color:#fff;text-shadow:0 0 8px #ff3cac,0 0 22px #ff3cac}
.pc{position:absolute;right:130px;top:26px;padding:6px 14px;border:1.5px solid #00e5ff;border-radius:6px;color:#bff8ff;box-shadow:0 0 8px #00e5ff66}
.pon{position:absolute;right:24px;top:24px;width:90px;height:34px;border-radius:6px;background:#ff3cac;text-align:center;line-height:34px;font-weight:700;box-shadow:0 0 16px #ff3cac,0 0 32px #ff3cac88}
.knob .l{color:#bff8ff;letter-spacing:2px;font-size:13px;text-transform:uppercase;text-shadow:0 0 6px #00e5ff}.knob .v{color:#fff;font-size:16px;text-shadow:0 0 8px #ff3cac}
.hint{position:absolute;left:28px;bottom:14px;font-size:12px;color:#7d6aa8}
.looper{border:1.5px solid #7a5cff;border-radius:12px;background:#0f0820e6;box-shadow:0 0 14px #7a5cff55}
.looper button{background:transparent;border:1.5px solid #00e5ff;border-radius:6px;color:#bff8ff;box-shadow:0 0 6px #00e5ff55}.lrec{border-color:#ff3c5a!important;color:#ffb3c0!important}
.lon{background:#00e5ff!important;color:#07030f!important;box-shadow:0 0 14px #00e5ff!important}
.lbar{background:#21153d;border-radius:5px}.lfill{background:linear-gradient(90deg,#00e5ff,#ff3cac);box-shadow:0 0 12px #ff3cac;border-radius:5px}
.ltitle{color:#c9b8ff}.ltime,.llvl{color:#bff8ff}.status{background:#050209;color:#6f5f95;border-top:1px solid #2a1f44}'''
    def bars(n):
        return "".join(f'<i style="background:{"#00e5ff" if i < 7 else "#ff3cac"};box-shadow:0 0 6px {"#00e5ff" if i < 7 else "#ff3cac"}"></i>' if i < n else "<i></i>" for i in range(12))
    chain = '<div class="chain"><div class="io">INPUT<div class="nm2">' + bars(7) + '</div>gate</div>'
    for n, s, c, on in BLOCKS:
        cls = "blk" + ("" if on else " off") + (" sel" if n == SELECTED else "")
        chain += f'<div class="{cls}" style="--c:{c}"><div class="nm">{n}</div><div class="sub">{s}</div><div class="led"></div>{"<div class=by>BYPASS</div>" if not on else ""}</div>'
    chain += '<div class="io">OUTPUT<div class="nm2">' + bars(8) + '</div>-12 dB</div></div>'
    panel = '<div class="panel"><div class="ph">AMP</div><div class="pc">Clean &#9662;</div><div class="pon">ON</div><div class="knobs">'
    panel += "".join(f'<div class="knob"><div class="l">{l}</div>{knob_neon(v)}<div class="v">{v:.1f}</div></div>' for l, v in KNOBS)
    panel += '</div><div class="hint">Master also drives the power amp (with sag).</div></div>'
    return page("neon", css, chain, panel)

# ---------------------------------------------------------------- 4. vintage analogico
def vintage():
    css = '''body{background:#1d1612;color:#efe3c4;font-family:Georgia;
background-image:repeating-linear-gradient(45deg,#ffffff06 0 2px,transparent 2px 5px),repeating-linear-gradient(-45deg,#00000030 0 2px,transparent 2px 5px)}
.top{background:linear-gradient(#3b2c22,#251b15);border-bottom:2px solid #b08d57;box-shadow:0 3px 10px #000a}
.logo{width:150px;font-family:"Georgia";font-style:italic;font-weight:700;font-size:30px;letter-spacing:1px;color:#e9d7a8;text-shadow:0 1px 0 #000,0 0 10px #e9a94455}
.top button,.combo,.ab{background:linear-gradient(#efe3c4,#d6c49a);border:1px solid #6b4b22;border-radius:3px;color:#2b1d10;font-family:Bahnschrift;letter-spacing:.5px;box-shadow:inset 0 1px 0 #fff8,0 2px 3px #000a}
.combo{background:#140f0b;color:#ffb347;font-family:Georgia;font-style:italic;font-size:15px;box-shadow:inset 0 2px 6px #000;border-color:#b08d57}
.ab .on{background:#8b1e1e;color:#f6e7c1}.rec{color:#8b1e1e!important;font-weight:700}
.chain{height:206px}
.io{width:80px;height:154px;padding:0;justify-content:center;background:linear-gradient(#3b2c22,#21170f);border:2px solid #b08d57;border-radius:6px;box-shadow:0 6px 12px #000c}
.blk{background:linear-gradient(#f3e7c6,#dccaa0);border:2px solid #b08d57;border-radius:6px;box-shadow:inset 0 0 0 3px #efe3c4,inset 0 0 0 4px #6b4b2255,0 8px 14px #000c;color:#2b1d10}
.blk .nm{position:absolute;left:0;right:0;top:44px;text-align:center;font-size:17px;font-weight:700;letter-spacing:1px;font-variant:small-caps}
.blk .sub{position:absolute;left:4px;right:4px;top:68px;text-align:center;font-size:10.5px;font-style:italic;color:#6b4b22}
.jewel{position:absolute;left:50%;top:12px;margin-left:-10px;width:20px;height:20px;border-radius:50%;background:radial-gradient(circle at 40% 35%,#ffd3c2,#e0301e 40%,#5c0d06 90%);border:2px solid #8a6a3a;box-shadow:0 0 12px #ff4a2a,0 0 26px #ff4a2a88}
.blk.off .jewel{background:radial-gradient(circle at 40% 35%,#a66,#4a0d08 60%,#1e0503);box-shadow:none}
.tog{position:absolute;left:50%;bottom:14px;margin-left:-14px;width:28px;height:28px;border-radius:50%;background:radial-gradient(circle,#ddd,#888 60%,#444);border:1px solid #333}
.tog::after{content:"";position:absolute;left:11px;top:-12px;width:6px;height:22px;border-radius:3px;background:linear-gradient(90deg,#999,#fff,#888)}
.blk.off .tog::after{top:14px}
.blk.off{filter:brightness(.72) sepia(.3)}.blk.sel{box-shadow:inset 0 0 0 3px #efe3c4,0 0 0 3px #e9a944,0 0 24px #e9a94499,0 8px 14px #000c}
.panel{background:#efe3c4;border-radius:10px;border:3px solid #b08d57;box-shadow:inset 0 0 0 6px #efe3c4,inset 0 0 0 8px #8a6a3a,inset 0 0 60px #b08d5755,0 16px 30px #000c;color:#2b1d10}
.panel::before{content:"";position:absolute;left:-3px;right:-3px;top:-3px;height:64px;border-radius:10px 10px 0 0;background:linear-gradient(#2a1f18,#1a130e);border-bottom:3px solid #b08d57}
.ph{position:absolute;left:30px;top:10px;font-size:32px;font-style:italic;font-weight:700;color:#e9d7a8;text-shadow:0 1px 0 #000}
.ph small{font-size:13px;font-style:normal;font-family:Bahnschrift;letter-spacing:3px;color:#b08d57;margin-left:14px}
.pc{position:absolute;right:150px;top:16px;padding:6px 14px;background:#140f0b;color:#ffb347;border:1px solid #b08d57;border-radius:3px;font-style:italic}
.pon{position:absolute;right:34px;top:12px;width:90px;height:40px;display:flex;align-items:center;gap:10px;font-family:Bahnschrift;font-size:12px;letter-spacing:2px;color:#e9d7a8}
.pon i{width:22px;height:22px;border-radius:50%;background:radial-gradient(circle at 40% 35%,#ffd3c2,#e0301e 40%,#5c0d06 90%);border:2px solid #8a6a3a;box-shadow:0 0 12px #ff4a2a}
.knobs{top:118px;gap:26px}.knob{gap:2px}.knob .l{font-family:Bahnschrift;letter-spacing:3px;font-size:13px;text-transform:uppercase;color:#3b2a1a}.knob .v{display:none}
.screws i{position:absolute;width:12px;height:12px;border-radius:50%;background:radial-gradient(circle at 40% 35%,#fff,#9a8a6a 60%,#5a4a2a)}
.hint{position:absolute;left:30px;bottom:16px;font-size:12px;font-style:italic;color:#6b4b22}
.looper{background:linear-gradient(#3b2c22,#21170f);border:2px solid #b08d57;border-radius:6px;box-shadow:0 6px 12px #000b}
.looper button{background:linear-gradient(#efe3c4,#d6c49a);border:1px solid #6b4b22;border-radius:3px;color:#2b1d10;font-family:Bahnschrift}.lrec{color:#8b1e1e!important;font-weight:700}
.lon{background:linear-gradient(#ffcf7a,#e9a944)!important;box-shadow:0 0 10px #e9a94499}
.lbar{background:#140f0b;border:1px solid #b08d57;border-radius:2px}.lfill{background:linear-gradient(90deg,#e9a944,#ffcf7a);box-shadow:0 0 8px #e9a944}
.ltitle{font-style:italic;font-weight:700;color:#e9d7a8;letter-spacing:1px}.ltime{font-family:Georgia;font-style:italic;color:#ffb347}.llvl{color:#e9d7a8}
.status{background:#120d0a;color:#8a7356;border-top:1px solid #3b2c22;font-family:Bahnschrift}'''
    chain = '<div class="chain"><div class="io">' + vu("INPUT", 0.55) + '</div>'
    for n, s, c, on in BLOCKS:
        cls = "blk" + ("" if on else " off") + (" sel" if n == SELECTED else "")
        chain += f'<div class="{cls}"><div class="jewel"></div><div class="nm">{n}</div><div class="sub">{s}</div><div class="tog"></div></div>'
    chain += '<div class="io">' + vu("OUTPUT", 0.68) + '</div></div>'
    panel = '<div class="panel"><div class="ph">Amp<small>CLEAN CHANNEL</small></div><div class="pc">Clean &#9662;</div><div class="pon"><i></i>ON</div>'
    panel += '<div class="screws"><i style="left:18px;top:80px"></i><i style="right:18px;top:80px"></i><i style="left:18px;bottom:18px"></i><i style="right:18px;bottom:18px"></i></div><div class="knobs">'
    panel += "".join(f'<div class="knob">{knob_vintage(v)}<div class="l">{l}</div></div>' for l, v in KNOBS)
    panel += '</div><div class="hint">Master also drives the power amp (with sag).</div></div>'
    return page("vintage", css, chain, panel)

for name, fn in [("1-premium-escuro", premium), ("2-pedaleira-realista", pedal), ("3-neon-synthwave", neon), ("4-vintage-analogico", vintage)]:
    (out / f"{name}.html").write_text(fn(), encoding="utf-8")
print("ok")
