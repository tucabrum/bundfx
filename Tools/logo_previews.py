"""Previews do logo BundFx: o traco do esboco do usuario com o gradiente das cores dos blocos do app.
Uso: python logo_previews.py <pasta_saida>"""
import sys, pathlib

out = pathlib.Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)

# gradiente do logo atual (cores de Drive, Amp, Cab, Mod, Delay, Reverb)
STOPS = ["#f2a33a", "#e8604c", "#9b87f5", "#e36fb4", "#3db7dc", "#4cc38a"]
def grad(gid, x1=0, x2=280):
    st = "".join(f'<stop offset="{i/(len(STOPS)-1):.2f}" stop-color="{c}"/>' for i, c in enumerate(STOPS))
    return f'<linearGradient id="{gid}" gradientUnits="userSpaceOnUse" x1="{x1}" y1="0" x2="{x2}" y2="0">{st}</linearGradient>'

# o esboco: sobe na esquerda, desce num vale largo, um "morrinho" no meio, outro vale e sobe na direita
SKETCH = "M6,8 C5,40 11,80 44,82 C70,84 88,79 101,70 C113,61 119,49 131,49 C143,49 150,61 163,67 C177,73 201,72 223,69 C251,65 268,50 273,12"
# variacao: o morrinho vira um pequeno ciclo de onda (sinal de audio)
WAVE = "M6,8 C5,40 11,80 44,82 C70,84 86,80 98,72 C106,66 110,46 118,46 C126,46 128,70 136,70 C144,70 146,50 154,52 C162,54 160,68 172,69 C186,71 205,71 223,69 C251,65 268,50 273,12"
# variacao geometrica: cantos mais firmes, pontas cortadas em diagonal (mais "marca")
GEO = "M8,6 L8,52 Q8,82 40,82 L84,82 Q96,82 106,72 L118,58 Q130,46 142,58 L154,70 Q160,76 172,76 L232,76 Q270,76 270,40 L270,6"

def mark(path, w=280, h=92, stroke=9, gid="g", extra="", double=False):
    if double:
        body = (f'<path d="{path}" fill="none" stroke="url(#{gid})" stroke-width="{stroke+8}" stroke-linecap="round" stroke-linejoin="round"/>'
                f'<path d="{path}" fill="none" stroke="#111317" stroke-width="{stroke-1}" stroke-linecap="round" stroke-linejoin="round"/>')
    else:
        body = (f'<path d="{path}" fill="none" stroke="url(#{gid})" stroke-width="{stroke+6}" stroke-linecap="round" stroke-linejoin="round" opacity=".25" filter="url(#blur{gid})"/>'
                f'<path d="{path}" fill="none" stroke="url(#{gid})" stroke-width="{stroke}" stroke-linecap="round" stroke-linejoin="round"/>')
    return (f'<svg viewBox="-6 -4 {w+12} {h+10}" xmlns="http://www.w3.org/2000/svg"><defs>{grad(gid)}'
            f'<filter id="blur{gid}" x="-20%" y="-50%" width="140%" height="200%"><feGaussianBlur stdDeviation="5"/></filter></defs>{body}{extra}</svg>')

def icon(path, size, gid, stroke=16, double=False):
    # icone quadrado arredondado escuro com a marca centralizada
    inner = mark(path, gid=gid, stroke=stroke, double=double).replace('<svg viewBox="-6 -4 292 102"', '<svg x="14" y="40" width="72" height="26" viewBox="-6 -4 292 102"')
    return (f'<svg width="{size}" height="{size}" viewBox="0 0 100 100" xmlns="http://www.w3.org/2000/svg">'
            f'<defs><linearGradient id="bg{gid}{size}" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#2a2e35"/><stop offset="1" stop-color="#121418"/></linearGradient></defs>'
            f'<rect x="2" y="2" width="96" height="96" rx="22" fill="url(#bg{gid}{size})" stroke="#3a3f48" stroke-width="1.5"/>{inner}</svg>')

VARIANTS = [
    ("1-traco-fiel", "Traço fiel", "O seu esboço quase sem mudanças: traço único, pontas arredondadas, brilho suave.", SKETCH, False, 9),
    ("2-onda", "Onda", "O morrinho do meio vira um ciclo de onda sonora, ligando o traço ao áudio.", WAVE, False, 9),
    ("3-cabo", "Cabo", "Traço duplo (contorno), lembrando um cabo de guitarra; fica bem em tamanhos grandes.", SKETCH, True, 9),
    ("4-geometrico", "Geométrico", "Mesma silhueta com curvas mais firmes e retas, mais cara de marca de equipamento.", GEO, False, 10),
]

for key, title, desc, path, double, sw in VARIANTS:
    g = key.replace("-", "")
    big = mark(path, gid=g + "a", stroke=sw, double=double)
    small = mark(path, gid=g + "b", stroke=sw + 4, double=double)
    word = ('<div class="word"><span class="b">Bund</span><span class="fx">Fx</span></div>')
    html = f'''<!DOCTYPE html><html><head><meta charset="utf-8"><style>
*{{margin:0;padding:0;box-sizing:border-box}} html,body{{width:1200px;height:720px;overflow:hidden}}
body{{background:radial-gradient(ellipse at 50% -10%,#262a31,#121418 60%,#0d0e11);font-family:Bahnschrift;color:#e9eaec}}
.hero{{position:absolute;left:60px;top:60px;width:1080px;height:360px;border-radius:22px;background:linear-gradient(160deg,#1f2228,#15171b);border:1px solid #30343b;
display:flex;align-items:center;justify-content:center;gap:40px;box-shadow:0 20px 50px #0009}}
.hero .m{{width:380px}}
.word{{font-size:112px;font-weight:700;letter-spacing:-2px;line-height:1}}
.word .b{{color:#f1f2f4}} .word .fx{{background:linear-gradient(90deg,{STOPS[2]},{STOPS[3]},{STOPS[4]},{STOPS[5]});-webkit-background-clip:text;color:transparent}}
.label{{position:absolute;left:60px;top:440px;font-size:30px;font-weight:600}}
.desc{{position:absolute;left:60px;top:482px;font-size:17px;color:#9aa0aa;width:620px}}
.bar{{position:absolute;left:60px;top:560px;width:700px;height:76px;border-radius:14px;background:linear-gradient(#22252b,#181a1e);border:1px solid #30343b;display:flex;align-items:center;padding:0 24px;gap:14px}}
.bar .m{{width:74px}} .bar .w{{font-size:28px;font-weight:700}} .bar .w span{{background:linear-gradient(90deg,{STOPS[2]},{STOPS[5]});-webkit-background-clip:text;color:transparent}}
.bar .fake{{margin-left:auto;display:flex;gap:8px}} .bar .fake i{{width:84px;height:36px;border-radius:8px;background:#262a31;border:1px solid #393e47}}
.icons{{position:absolute;left:800px;top:540px;display:flex;align-items:flex-end;gap:26px}}
.icons div{{display:flex;flex-direction:column;align-items:center;gap:8px;font-size:13px;color:#8a8f99}}
.light{{position:absolute;left:60px;top:652px;width:700px;height:0}}
</style></head><body>
<div class="hero"><div class="m">{big}</div>{word}</div>
<div class="label">{title}</div><div class="desc">{desc}</div>
<div class="bar"><div class="m">{small}</div><div class="w">Bund<span>Fx</span></div><div class="fake"><i></i><i></i><i></i></div></div>
<div class="icons"><div>{icon(path, 128, g + "i1", double=double)}ícone</div><div>{icon(path, 64, g + "i2", double=double)}64 px</div><div>{icon(path, 32, g + "i3", double=double)}32 px</div></div>
</body></html>'''
    (out / f"logo-{key}.html").write_text(html, encoding="utf-8")
print("ok")
