"""Faux FL Studio pour tester le script « localHeart » sans FL.

Charge le vrai device_localHeart.py (celui que le plugin a installé), lui donne des
modules channels / general / midi / mixer / patterns qui imitent FL, appelle OnInit
puis OnIdle toutes les 20 ms (comme FL), et écrit à la fin ce que « FL » contient.

    python3 fakefl.py <dossier du script> <résultat.json> <secondes> <channels séparés par |> [tempo_utilisateur@seconde]
"""
import json
import sys
import time
import types

folder, out, seconds, chans = sys.argv[1], sys.argv[2], float(sys.argv[3]), sys.argv[4].split("|")
user_tempo = None
if len(sys.argv) > 5:
    v, at = sys.argv[5].split("@")
    user_tempo = (float(v), float(at))

fl = {
    "tempo": 120000,
    "patterns": {1: {"name": "Pattern 1", "color": 0x5F7581, "length": 16, "default": True}},
    "current": 1,
    "channels": chans,
    "grid": {},        # (canal, pattern) -> {pas: 1}
    "params": {},      # (canal, pattern, pas, param) -> valeur
    "calls": [],
}

midi = types.ModuleType("midi")
midi.REC_Tempo = 0x10000 + 5
midi.REC_Control = 1 | 4 | 8
midi.REC_UpdateControl = 16
midi.pPitch, midi.pVelocity = 0, 1


def _rec(name, *a):
    fl["calls"].append([name] + list(a))


general = types.ModuleType("general")


def processRECEvent(event, value, flags):
    _rec("processRECEvent", event, value)
    if event == midi.REC_Tempo:
        fl["tempo"] = value
    return value


general.processRECEvent = processRECEvent

mixer = types.ModuleType("mixer")
mixer.getCurrentTempo = lambda asInt=False: fl["tempo"] if asInt else fl["tempo"] / 1000.0

patterns = types.ModuleType("patterns")
patterns.patternMax = lambda: max(fl["patterns"])
patterns.patternNumber = lambda: fl["current"]
patterns.getPatternName = lambda i: fl["patterns"].get(i, {}).get("name", "Pattern %d" % i)
patterns.getPatternColor = lambda i: fl["patterns"].get(i, {}).get("color", 0)
patterns.getPatternLength = lambda i: fl["patterns"].get(i, {}).get("length", 16)


def _pat(i):
    return fl["patterns"].setdefault(i, {"name": "Pattern %d" % i, "color": 0x5F7581, "length": 16, "default": True})


def setPatternName(i, n):
    _rec("setPatternName", i, n)
    _pat(i)["name"] = n


def setPatternColor(i, c):
    _pat(i)["color"] = c


def setPatternLength(i, n):
    _pat(i)["length"] = n


def jumpToPattern(i):
    _pat(i)
    fl["current"] = i


def findFirstNextEmptyPat(flags, x=-1, y=-1):
    _rec("findFirstNextEmptyPat", flags)
    n = max(fl["patterns"]) + 1
    _pat(n)
    fl["current"] = n


patterns.setPatternName, patterns.setPatternColor, patterns.setPatternLength = setPatternName, setPatternColor, setPatternLength
patterns.jumpToPattern, patterns.findFirstNextEmptyPat = jumpToPattern, findFirstNextEmptyPat

channels = types.ModuleType("channels")
channels.channelCount = lambda globalCount=False: len(fl["channels"])
channels.getChannelName = lambda i, useGlobalIndex=False: fl["channels"][i]


def getGridBit(ch, pos, g=False):
    return fl["grid"].get((ch, fl["current"]), {}).get(pos, 0)


def setGridBit(ch, pos, v, g=False):
    fl["grid"].setdefault((ch, fl["current"]), {})[pos] = v


def setStepParameterByIndex(ch, pat, step, param, value, g=False):
    fl["params"][(ch, pat, step, param)] = value


channels.getGridBit, channels.setGridBit, channels.setStepParameterByIndex = getGridBit, setGridBit, setStepParameterByIndex

for m in (midi, general, mixer, patterns, channels):
    sys.modules[m.__name__] = m

src = open(folder + "/device_localHeart.py", encoding="utf-8").read()
script = types.ModuleType("device_localHeart")
exec(compile(src, "device_localHeart.py", "exec"), script.__dict__)   # comme FL : pas de __file__

script.OnInit()
t0 = time.time()
while time.time() - t0 < seconds:
    script.OnIdle()
    if user_tempo and time.time() - t0 > user_tempo[1]:
        fl["tempo"] = int(user_tempo[0] * 1000)     # l'utilisateur change le tempo dans FL
        user_tempo = None
    time.sleep(0.02)

grid = {}
for (ch, pat), bits in fl["grid"].items():
    on = sorted(p for p, v in bits.items() if v)
    if on:
        grid["%s|%d" % (fl["channels"][ch], pat)] = [[p, fl["params"].get((ch, pat, p, 0)), fl["params"].get((ch, pat, p, 1))] for p in on]
result = {
    "tempo": fl["tempo"] / 1000.0,
    "patterns": {str(k): v for k, v in fl["patterns"].items()},
    "current": fl["current"],
    "grid": grid,
    "calls": len(fl["calls"]),
    "errors": script._state["errors"],
}
with open(out, "w", encoding="utf-8") as f:
    json.dump(result, f, indent=1)
