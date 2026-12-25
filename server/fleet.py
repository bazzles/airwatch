"""The board's network-name rules on the server: police / agency names and the
Fire / EMS / transit / school fleet rules, the same as airwatch_v2/airwatch_match.h
(test_smoke.py reads that file and fails if these tables differ from it, and runs
tools/fleet_cases.txt through decide() as tools/fleet_test.cpp does on the board's
own code). Used for the review page's "Silenced as fleet" list."""

# (pattern, label, police / maybe / minor, how it matches), from ssidTargets
SSID_TARGETS = [
    ('AXON', 'Axon Fleet/Body', 'police', 'prefix'),
    ('WATCHGUARD', 'WatchGuard Video', 'police', 'prefix'),
    ('VISTA', 'Motorola Vista', 'maybe', 'prefix'),
    ('POLICE', 'Police Network', 'police', 'substring'),
    ('PATROL', 'Patrol Unit', 'police', 'substring'),
    ('GETAC', 'Getac Unit', 'police', 'prefix'),
    ('MDT-', 'Mobile Terminal', 'police', 'prefix'),
    ('COBAN', 'Coban Unit', 'police', 'prefix'),
    ('PANCAR', 'Panasonic Fleet', 'police', 'prefix'),
    ('L3-MOBILE', 'L3 MobileVision', 'police', 'prefix'),
    ('FIRSTNET', 'FirstNet Uplink', 'maybe', 'prefix'),
    ('CRADLEPOINT', 'Cradlepoint', 'maybe', 'prefix'),
    ('CRADLPT', 'Cradlepoint', 'maybe', 'prefix'),
    ('SIERRA', 'Sierra AirLink', 'maybe', 'prefix'),
    ('AIRLINK', 'Sierra AirLink', 'maybe', 'prefix'),
    ('COVA-VASP', 'VA State Police', 'police', 'substring'),
    ('COVA-', 'VA State network', 'maybe', 'prefix'),
    ('VASP', 'VA State Police?', 'maybe', 'word'),
    ('VIRGINIA_HOTSPOT', 'VA State Hotspot', 'maybe', 'prefix'),
    ('VSP', 'State Police', 'maybe', 'prefix'),
    ('SHERIFF', 'Sheriff Dept', 'maybe', 'substring'),
    ('PD-', 'Police Dept', 'police', 'prefix'),
    ('_PJ-773', 'PocketJet printer', 'maybe', 'substring'),
    ('_PJ-883', 'PocketJet printer', 'maybe', 'substring'),
    ('DIGI-TX54-', 'Digi vehicle router', 'maybe', 'prefix'),
    ('DIGI-TX64-', 'Digi vehicle router', 'maybe', 'prefix'),
    ('GOVT', 'Govt laptop', 'maybe', 'word'),
    ('M-RADIOCONFIG', 'Motorola RadioCfg', 'maybe', 'prefix'),
    ('STATE_POL', 'State Police', 'maybe', 'prefix'),
    ('GRTC-MT', 'GRTC/Henrico unit', 'maybe', 'prefix'),
    ('GRTC-RADIO', 'GRTC/Henrico unit', 'maybe', 'exact'),
    ('IBR6', 'Cradlepoint IBR', 'maybe', 'prefix'),
    ('IBR9', 'Cradlepoint IBR', 'maybe', 'prefix'),
    ('IBR1', 'Cradlepoint IBR', 'maybe', 'prefix'),
    ('R1900-', 'Cradlepoint R1900', 'maybe', 'prefix'),
    ('R920-', 'Cradlepoint R920', 'maybe', 'prefix'),
    ('R980-', 'Cradlepoint R980', 'maybe', 'prefix'),
    ('R2100-', 'Cradlepoint R2100', 'maybe', 'prefix'),
    ('4RE-', 'WatchGuard 4RE?', 'maybe', 'prefix'),
    ('4RE_', 'WatchGuard 4RE?', 'maybe', 'prefix'),
    ('M500-', 'WatchGuard M500?', 'maybe', 'prefix'),
    ('V300-', 'WatchGuard V300?', 'maybe', 'prefix'),
    ('V700-', 'WatchGuard V700?', 'maybe', 'prefix'),
    ('MP70-', 'Sierra MP70?', 'maybe', 'prefix'),
    ('MP70_', 'Sierra MP70?', 'maybe', 'prefix'),
    ('MG90-', 'Sierra MG90?', 'maybe', 'prefix'),
    ('MG90_', 'Sierra MG90?', 'maybe', 'prefix'),
    ('XR60-', 'Sierra XR60?', 'maybe', 'prefix'),
    ('XR80-', 'Sierra XR80?', 'maybe', 'prefix'),
    ('XR90-', 'Sierra XR90?', 'maybe', 'prefix'),
    ('AB2-', 'Axon Body 2?', 'maybe', 'prefix'),
    ('AB3-', 'Axon Body 3?', 'maybe', 'prefix'),
    ('AB4-', 'Axon Body 4?', 'maybe', 'prefix'),
    ('ARBITRATOR', 'Arbitrator Video', 'maybe', 'substring'),
    ('BODYWORN', 'BodyWorn Cam', 'maybe', 'substring'),
]
# ignoredSsidTargets: (pattern, how it matches, the silenced router's label)
FLEET_RULES = [
    ('FIRE', 'substring', 'Fire/EMS/school'),
    ('RESCUE', 'substring', 'Fire/EMS/school'),
    ('AMBULANCE', 'substring', 'Fire/EMS/school'),
    ('TRANSIT', 'substring', 'Fire/EMS/school'),
    ('SCHOOL', 'substring', 'Fire/EMS/school'),
    ('EMS', 'token_start', 'Fire/EMS/school'),
    ('EMT', 'word', 'Fire/EMS/school'),
    ('BUS', 'word', 'Fire/EMS/school'),
    ('MEDIC', 'token_end', 'Fire/EMS/school'),
    ('ENGINE', 'token_end', 'Fire/EMS/school'),
    ('LADDER', 'token_end', 'Fire/EMS/school'),
    ('GMREPCR', 'prefix', 'Fire/EMS/school'),
    ('RAA', 'exact', 'Fire/EMS/school'),
    ('GOENERGY', 'prefix', 'Commercial fleet'),
    ('LWTRANS', 'prefix', 'Commercial fleet'),
    ('NIFLEET', 'prefix', 'Commercial fleet'),
    ('H2H-', 'prefix', 'Commercial fleet'),
    ('WHUIS', 'exact', 'Business router'),
    ('WHMICROS', 'exact', 'Business router'),
    ('BURGER HAVEN', 'prefix', 'Business router'),
    ('OEMS', 'prefix', 'Commercial fleet'),
    ('CLUB DEMONSTRATION', 'prefix', 'Business router'),
    ('H&R BLOCK', 'prefix', 'Business router'),
]
# ignoredSsidExceptions: blanked out before the fleet check
FLEET_EXCEPTIONS = ['FIREWALL', 'FIRESTONE', 'FIREFOX', 'FIREFLY', 'FIRETV', 'FIRE TV', 'FIRESTICK', 'FIRE STICK', 'FIREPLACE', 'FIRESIDE', 'CAMPFIRE', 'BONFIRE', 'SPITFIRE', 'FIREBIRD', 'FIREBALL', 'FIREHOUSE SUBS']
# fleetProofSsidPatterns: LOW agency names a fleet word never silences
FLEET_PROOF = ['SHERIFF', 'VSP', 'VASP', 'STATE_POL']
# fireSearchPrefixes: a device searching for (or joining) one is the fire department's
FIRE_SEARCH = ['HENRICOFIRE']
MAX_LEN = 32
_RANK = {"police": 0, "maybe": 1, "minor": 2}


def _letter(c):
    return "A" <= c <= "Z"


def matches(text, pattern, how):
    """patternMatches(): text is upper case."""
    if how == "exact":
        return text == pattern
    if how == "prefix":
        return text.startswith(pattern)
    if how == "substring":
        return pattern in text
    n, i = len(pattern), text.find(pattern)
    while i >= 0:
        after = text[i + n] if i + n < len(text) else ""
        after_ok = how == "token_start" or not _letter(after)
        before_ok = how == "token_end" or i == 0 or not _letter(text[i - 1])
        if after_ok and before_ok:
            return True
        i = text.find(pattern, i + 1)
    return False


def name_signature(text, proof_only=False):
    """matchSSID(): the strongest name signature (then the longest pattern), or None.
    proof_only: fleetProofSsid(), only those a fleet word cannot silence."""
    best = None
    for t in SSID_TARGETS:
        if proof_only and not (t[2] == "police" or t[0] in FLEET_PROOF):
            continue
        if matches(text, t[0], t[3]) and (best is None or _RANK[t[2]] < _RANK[best[2]] or
                                          (_RANK[t[2]] == _RANK[best[2]] and len(t[0]) > len(best[0]))):
            best = t
    return best


def fleet_rule(text):
    """ignoredSsidRule(): the fleet pattern the name matches, or None."""
    if not text:
        return None
    s = text[:MAX_LEN]
    if "FIRE" in s:
        for x in FLEET_EXCEPTIONS:
            s = s.replace(x, " " * len(x))
    for p, how, _label in FLEET_RULES:
        if matches(s, p, how):
            return p
    return None


def decide(name):
    """classifySsid() for a network name as heard: ("police" | "maybe" | "minor" | "fleet" | "none",
    the pattern that decided it or None)."""
    text = (name or "")[:MAX_LEN].upper()
    sig = name_signature(text)
    if sig and (sig[2] == "police" or sig[0] in FLEET_PROOF):
        return sig[2], sig[0]
    rule = fleet_rule(text)
    if rule:
        sig = name_signature(text, proof_only=True)   # an agency's name beside the maker's and the fleet word
        if not sig:
            return "fleet", rule
    return (sig[2], sig[0]) if sig else ("none", None)


def fire_search_name(name):
    """isFireSearchName(): a fire department's own network."""
    return (name or "")[:MAX_LEN].upper().startswith(tuple(FIRE_SEARCH))


def beats_fleet(name):
    """ssidBeatsFleet() of what the board makes of the name: a police signature or a police
    agency's (Sheriff, State Police)."""
    category, pattern = decide(name)
    return category == "police" or pattern in FLEET_PROOF


def word_continues(name, rule):
    """Does the fleet word run on into more letters everywhere it appears ("TRANSITION",
    "FIREWORKS", "SCHOOLHOUSE")? A hint the name may not be a fleet (harmless, but worth a
    look). A name joined on in front ("HENRICOFIRE") is how fleets are often named: not flagged."""
    text, n = (name or "")[:MAX_LEN].upper(), len(rule or "")
    if not rule:
        return False
    i = text.find(rule)
    while i >= 0:
        after = text[i + n] if i + n < len(text) else ""
        if not _letter(after):
            return False
        i = text.find(rule, i + 1)
    return True
