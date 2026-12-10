# name=localHeart
# supportedDevices=localHeart
# url=https://github.com/DIVINUNRATED/localHeart
"""localHeart -> FL Studio : tempo, patterns et pas du channel rack.

Installé (et remplacé à chaque version) par le plugin localHeart dans
Settings/Hardware/localHeart. Le plugin écrit ce qu'il veut voir dans FL
dans "to-fl.json" ; ce script l'applique depuis OnIdle (le fil principal de FL)
et écrit ce qu'il voit dans "from-fl.json".

- Tempo : celui de localHeart.
- Patterns : même nombre, mêmes noms, mêmes couleurs, même pattern choisi.
- Pas : pour chaque piste localHeart, le channel FL du même nom reçoit ses notes
  en pas (1/16), avec la hauteur et la vélocité de chaque note.
FL ne permet pas à un script de créer un channel : glisse la piste depuis le
channel rack de localHeart vers celui de FL pour le créer, le lien se fait seul.
"""

import json
import os
import time

try:
    import channels
    import general
    import midi
    import mixer
    import patterns
except ImportError:          # hors de FL (tests) : les modules sont fournis par le banc de test
    channels = general = midi = mixer = patterns = None

FOLDER = "@@FOLDER@@"        # remplacé par le plugin à l'installation
TO_FL = FOLDER + "/to-fl.json"
FROM_FL = FOLDER + "/from-fl.json"
FFNEP_DONT_PROMPT_NAME = 2
VERSION = 1

_state = {"mtime": None, "seq": -1, "pending": None, "written": {}, "tick": 0, "last_status": 0.0,
          "errors": [], "tempo_sent": None}


def _read_wanted():
    """Le fichier du plugin, s'il a changé depuis la dernière lecture."""
    try:
        mtime = os.path.getmtime(TO_FL)
    except Exception:
        _state["tick"] += 1
        if _state["tick"] % 10:
            return None
        mtime = -1.0
    if mtime == _state["mtime"] and mtime != -1.0:
        return None
    try:
        with open(TO_FL, "r") as f:
            data = json.loads(f.read())
    except Exception:
        return None
    _state["mtime"] = mtime
    if data.get("seq") == _state["seq"]:
        return None
    return data


def _channel_index(name):
    """Le channel FL qui porte ce nom (sans tenir compte des majuscules ni de l'extension)."""
    want = name.strip().lower()
    for i in range(channels.channelCount(True)):
        have = channels.getChannelName(i, True).strip().lower()
        if have == want or os.path.splitext(have)[0] == want:
            return i
    return -1


def _ensure_pattern(number):
    """FL a au moins `number` patterns (on crée les suivants vides)."""
    guard = 0
    while patterns.patternMax() < number and guard < 999:
        before = patterns.patternMax()
        patterns.findFirstNextEmptyPat(FFNEP_DONT_PROMPT_NAME)
        guard += 1
        if patterns.patternMax() <= before and patterns.patternNumber() <= before:
            break


def _apply_tempo(data):
    bpm = data.get("bpm")
    if not bpm:
        return
    now = mixer.getCurrentTempo(True) / 1000.0
    if abs(now - bpm) > 0.0005:
        general.processRECEvent(midi.REC_Tempo, int(round(bpm * 1000)), midi.REC_Control | midi.REC_UpdateControl)
    _state["tempo_sent"] = bpm


def _apply_patterns(data):
    pats = data.get("patterns", [])
    if not pats:
        return
    _ensure_pattern(len(pats))
    for i, p in enumerate(pats, start=1):
        if patterns.getPatternName(i) != p["name"]:
            patterns.setPatternName(i, p["name"])
        col = p.get("color")
        if col is not None and patterns.getPatternColor(i) != col:
            patterns.setPatternColor(i, col)
        beats = p.get("beats")
        if beats and patterns.getPatternLength(i) != beats:
            patterns.setPatternLength(i, beats)


def _apply_steps(data):
    """Les pas de chaque piste liée, pattern par pattern (FL écrit les pas dans le pattern choisi)."""
    linked = []
    todo = []
    for tr in data.get("tracks", []):
        ch = _channel_index(tr["name"])
        if ch < 0:
            continue
        linked.append(tr["name"])
        for key, steps in tr.get("steps", {}).items():
            number = int(key)
            length = int(tr.get("len", {}).get(key, 16))
            sig = json.dumps([ch, length, steps])
            if _state["written"].get((tr["name"], number)) != sig:
                todo.append((tr["name"], ch, number, length, steps, sig))
    if todo:
        back = patterns.patternNumber()
        for name, ch, number, length, steps, sig in sorted(todo, key=lambda t: t[2]):
            if patterns.patternNumber() != number:
                patterns.jumpToPattern(number)
            on = {}
            for s in steps:
                on[int(s[0])] = s
            for pos in range(length):
                want = 1 if pos in on else 0
                if channels.getGridBit(ch, pos, True) != want:
                    channels.setGridBit(ch, pos, want, True)
                if want:
                    st = on[pos]
                    channels.setStepParameterByIndex(ch, number, pos, midi.pPitch, int(st[1]), True)
                    channels.setStepParameterByIndex(ch, number, pos, midi.pVelocity, int(st[2]), True)
            _state["written"][(name, number)] = sig
        if patterns.patternNumber() != back:
            patterns.jumpToPattern(back)
    return linked


def _apply(data):
    linked = []
    if data.get("tempoOn", True):
        _apply_tempo(data)
    if data.get("patternsOn", True):
        _apply_patterns(data)
    if data.get("stepsOn", True):
        linked = _apply_steps(data)
    cur = data.get("current")
    if data.get("patternsOn", True) and cur and patterns.patternNumber() != cur:
        patterns.jumpToPattern(cur)
    _state["linked"] = linked


def _write_status():
    names = []
    try:
        for i in range(channels.channelCount(True)):
            names.append(channels.getChannelName(i, True))
        status = {
            "version": VERSION,
            "time": time.time(),
            "applied": _state["seq"],
            "tempo": mixer.getCurrentTempo(True) / 1000.0,
            "pattern": patterns.patternNumber(),
            "patternCount": patterns.patternMax(),
            "channels": names,
            "linked": _state.get("linked", []),
            "errors": _state["errors"][-5:],
        }
        with open(FROM_FL, "w") as f:
            f.write(json.dumps(status))
    except Exception as exc:
        _state["errors"].append("statut : %s" % exc)


def OnInit():
    _state["written"] = {}
    _write_status()


def OnIdle():
    data = _read_wanted()
    if data is not None:
        _state["pending"] = data
    if _state["pending"] is not None:
        try:
            _apply(_state["pending"])
            _state["seq"] = _state["pending"].get("seq", -1)
            _state["pending"] = None
            _write_status()
        except RuntimeError as exc:
            # FL refuse parfois une modif « unsafe at current time » : on réessaie au prochain passage
            if "unsafe" not in str(exc):
                _state["errors"].append(str(exc))
                _state["pending"] = None
        except Exception as exc:
            _state["errors"].append("%s: %s" % (type(exc).__name__, exc))
            _state["pending"] = None
    if time.time() - _state["last_status"] > 1.0:
        _state["last_status"] = time.time()
        _write_status()


def OnProjectLoad(status):
    # Nouveau projet dans FL : tout est à réécrire
    _state["written"] = {}
    _state["seq"] = -1
    _state["mtime"] = None
