"""Makes compare.html: what the 3DS version should show at any wave, to hold
next to the PC game. The formulas match app/source/run.c and game.c."""
import json

PAGE = """<!DOCTYPE html>
<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>Compare with the PC game</title>
<style>
body { font: 16px/1.5 system-ui, sans-serif; margin: 0 auto; max-width: 960px; padding: 16px; background: #1c1922; color: #eceaf0; }
h1 { font-size: 26px; margin: 8px 0; } h2 { font-size: 20px; margin: 32px 0 8px; }
p { color: #bdb7c8; max-width: 65ch; }
form { position: sticky; top: 0; background: #2a2633; padding: 12px; border-radius: 8px; display: flex; flex-wrap: wrap; gap: 16px; }
label { display: flex; gap: 8px; align-items: center; }
input, select { font: inherit; background: #1c1922; color: inherit; border: 1px solid #6b6478; border-radius: 4px; padding: 4px 8px; width: 90px; }
select { width: auto; }
.wide { overflow-x: auto; }
table { border-collapse: collapse; width: 100%; font-variant-numeric: tabular-nums; }
th, td { text-align: right; padding: 4px 10px; border-bottom: 1px solid #3a3546; white-space: nowrap; }
th:first-child, td:first-child { text-align: left; } th { color: #ffd654; }
</style>
<h1>Compare with the PC game</h1>
<p>Pick a wave and Danger level, then check these numbers against the PC version. Made from your own copy, so keep it to yourself.</p>
<form><label>Wave <input id="wave" type="number" min="1" max="20" value="1"></label>
<label>Danger <select id="danger"></select></label>
<label>Luck <input id="luck" type="number" value="0"></label>
<label>Attack Speed <input id="speed" type="number" value="0"></label></form>
<h2>Chances and rerolls</h2><div class="wide"><table id="odds"></table></div>
<h2>Enemies</h2><p>Health and touch damage with no items.</p><div class="wide"><table id="enemies"></table></div>
<h2>Items</h2><p>Shop price for a character without price changes.</p><div class="wide"><table id="items"></table></div>
<h2>Weapons</h2><p>Damage and time between attacks with no other stats.</p><div class="wide"><table id="weapons"></table></div>
<script>
const DATA = /*DATA*/;
const at = id => Number(document.getElementById(id).value) || 0;
const round = Math.round, percent = v => (v * 100).toFixed(1) + "%";
function enemyNumbers(e, wave, danger) {
  const d = DATA.dangers[danger], grown = (base, more) => round(base + more * (wave - 1));
  let health = grown(e.health, e.moreHealth) * (1 + d.health / 100), damage = grown(e.damage, e.moreDamage) * (1 + d.damage / 100);
  if (e.boss) {
    health *= wave === 20 && d.two ? 0.75 : wave <= 8 ? 0.5 : wave <= 12 ? 0.75 : 1;
    if (wave > 8 && wave <= 12) damage *= 0.75;
  }
  return [Math.max(1, round(health)), round(damage)];
}
function price(base, wave, danger) {
  return Math.max(1, Math.floor(base + wave + base * wave * (0.1 + DATA.dangers[danger].inflation / 1000) + 1e-6));
}
function odds(step, luck) {
  const l = luck / 100, times = l >= 0 ? 1 + l : 1 / (1 - l);
  const rare = DATA.rarity.map(r => Math.max(0, Math.min(r.most, (step - r.first) * r.gain * times)));
  const [blue, purple, red] = rare;
  return [1 - Math.max(blue, purple, red), Math.max(0, blue - Math.max(purple, red)), Math.max(0, purple - red), red];
}
function seconds(w, quick) {
  const s = quick / 100, more = 1 + Math.max(0, s),
    wait = Math.max(DATA.least, Math.floor(0.001 + (s >= 0 ? w.cooldown / (1 + s) : w.cooldown * (1 - s)))) / 60;
  if (!w.melee) return wait + w.recoil / more * 2;
  const reach = Math.max(25, w.range) / Math.min(120, Math.max(70, 70 * (1 + s / 3)));
  return wait + w.recoil / more + (Math.max(0.01, 0.2 - s / 10) + reach * 0.15) / 2 + 0.2 / (1 + 3 * Math.max(0, s));
}
function drops(wave) { return wave < DATA.fallFrom ? 1 : Math.max(DATA.leastDrop, 1 - DATA.fall * wave); }
function reroll(wave, done) { return Math.floor(wave * 0.75) + Math.max(1, Math.floor(wave * 0.4)) * (1 + done); }
function fill(id, head, rows) {
  const row = (tag, cells) => { const tr = document.createElement("tr"); cells.forEach(c => { const x = document.createElement(tag); x.textContent = c; tr.append(x); }); return tr; };
  document.getElementById(id).replaceChildren(row("th", head), ...rows.map(r => row("td", r)));
}
function show() {
  const wave = Math.min(20, Math.max(1, at("wave"))), danger = at("danger"), luck = at("luck"), quick = at("speed");
  fill("odds", ["", "Common", "Tier 2", "Tier 3", "Tier 4"], [["Shop rarity after this wave", ...odds(wave, luck).map(percent)]]);
  document.getElementById("odds").append(...[["First four rerolls", ...[0, 1, 2, 3].map(n => reroll(wave, n))],
    ["Enemy drops its materials", percent(drops(wave)), "", "", ""], ["The same in a horde", percent(drops(wave) * DATA.horde), "", "", ""]].map(r => {
      const tr = document.createElement("tr"); r.forEach(c => { const td = document.createElement("td"); td.textContent = c; tr.append(td); }); return tr; }));
  fill("enemies", ["Enemy", "Health", "Damage", "Speed", "Materials"], DATA.enemies.map(e => [e.name, ...enemyNumbers(e, wave, danger),
    e.spread ? (e.speed - e.spread) + " to " + (e.speed + e.spread) : e.speed, e.value]));
  fill("items", ["Item", "Tier", "Base", "Price"], DATA.items.map(i => [i.name, i.tier, i.price, price(i.price, wave, danger)]));
  fill("weapons", ["Weapon", "Tier", "Damage", "Seconds", "Range", "Price"], DATA.weapons.map(w => [w.name, w.tier, w.damage, seconds(w, quick).toFixed(2), w.range, price(w.price, wave, danger)]));
}
if (typeof document !== "undefined") {
  DATA.dangers.forEach((d, i) => document.getElementById("danger").add(new Option(i > 5 ? "Nightmare" : i, i)));
  document.querySelector("form").addEventListener("input", show);
  document.querySelector("form").addEventListener("submit", e => e.preventDefault());
  show();
}
</script></html>
"""


def write(pack, path):
    """pack: a finished Pack, whose lines hold every number the 3DS will use."""
    tables, setting = pack.tables, {}
    for line in pack.lines:
        words = line.split(" ")
        if words[0] == "setting":
            setting[words[1]] = float(words[2])         # later lines win, as on the 3DS
    dangers = [line.split(" ")[1:] for line in pack.lines if line.startswith("danger ")]
    data = {
        "least": setting["least_cooldown"], "fallFrom": setting["drops_fall_from"], "fall": setting["drops_fall"],
        "leastDrop": setting["least_drop_chance"], "horde": setting["horde_drops"],
        "dangers": [{"health": float(d[0]), "damage": float(d[1]), "two": d[3] == "1", "inflation": 10 * float(d[5]) / 10} for d in dangers],
        "rarity": [{"first": setting[n + "_first"], "gain": setting[n + "_gain"], "most": setting[n + "_most"]} for n in ("blue", "purple", "red")],
        "enemies": sorted(({"name": e["label"].replace("_", " ").title(), "health": e["stats"]["health"], "moreHealth": e["stats"]["health_increase_each_wave"],
                            "damage": e["stats"]["damage"], "moreDamage": e["stats"]["damage_increase_each_wave"], "speed": e["stats"]["speed"],
                            "spread": e["stats"]["speed_randomization"], "value": e["stats"]["value"],
                            "boss": bool({"boss", "elite"} & set(e["kinds"]))} for e in tables["enemies"].values()), key=lambda e: (e["boss"], e["name"])),
        "items": sorted(({"name": i["label"], "tier": i["tier"] + 1, "price": i["value"]} for i in tables["items"].values() if i["can_be_looted"]),
                        key=lambda i: i["name"]),
        "weapons": sorted(({"name": w["label"], "tier": w["tier"] + 1, "price": w["value"], "damage": w["stats"]["damage"], "melee": w["type"] == 0,
                            "cooldown": w["stats"]["cooldown"], "recoil": w["stats"]["recoil_duration"], "range": w["stats"]["max_range"]}
                           for w in tables["weapons"].values()), key=lambda w: (w["name"], w["tier"])),
    }
    text = json.dumps(data, ensure_ascii=False).replace("<", "\\u003c")
    with open(path, "w", encoding="utf-8") as handle:
        handle.write(PAGE.replace("/*DATA*/", text))
