#!/usr/bin/env python3
"""Build a private Empire r65 player, SEAF and exertion overlay from the sealed corpus."""
import importlib
import re
import wave
from collections import Counter, defaultdict
from pathlib import Path

import numpy as np

G = importlib.import_module('verify-voices-v25')
LIB = G.LIB

# Exact source subtitle alternatives, constrained to the one assigned persona.
RULES = [
    ('contact', r'contact|enemy (spotted|patrol|elite)|heavy|bugs|squids|illuminate|dangerous wildlife',
     'Enemy contact|Target spotted|Enemy spotted|Enemy located|Got a hostile|Contact|Ah Enemy|Enemy Enemy here'),
    ('target', r'(that|first|second|third|fourth|fifth|6th|sixth|3rd) one',
     'Target spotted|Enemy contact|Target acquired|Enemy located|Contact on target|Enemy spotted|Enemy Enemy here'),
    ('affirmative', r'affirmative|yes|yeah', 'Affirmative|Yes|Confirmed|Copy|I copy|Roger that|Understood|A-alright|Oh Okay'),
    ('acknowledge', r'im on it|ill take it|ive got this one|weapons ready|load ?out confirmed|strat(egy|egies|agem|egum) selected',
     'On it|Got it|I got it|You got it|Understood|Got I got it|Yes Alright Got it|Acknowledged|Copy that'),
    ('engage', r'engaging|joining the fray|ready to liberate|lets do this',
     'Moving to engage|Engaging|Attacking enemy|Engaging the enemy|Attacking the target|Here I go|Here we go|Firing'),
    ('attack', r'get some( get some)?|kill (em|them) all( aha)?|freedom fire|eat this|say hello to democracy|burn in the fires of democracy',
     'Fire|Blast em|Get em|Fire at will|Fire on the enemy|Open fire|Focus your fire|Hit em|Squad Fire|Take that|Aim Fire|Firing'),
    ('warning', r'danger|watch out|run|steering clear',
     'Watch out|Get down|Be careful|Take cover|Watch it|Stand clear|Duck|Look alive|G-get back'),
    ('retreat', r'fall back', 'Get back|Move back|G-get back|Step back'),
    ('move', r'move( move){0,2}', 'Move|Move Move|Keep moving|Move it'),
    ('reload', r'reloading( support weapon)?|gotta reload|i need to reload|need to reload|got a reload|new mag|changing ice|swapping internal cooling element',
     'Reloading|I need to reload|Cover me|Cover me while I do this|Cover me I need a second'),
    ('backup', r'(deploying|sending out an) sos( beacon)?|sos',
     'Help|Help Help|Someone help|I need assistance|Requesting assistance|Agh I need help|Help Someone help|Someone Anyone Help'),
    ('nice', r'nice', 'Good work guys|Nice work The Empire will be happy'),
    ('heading', r'heading there now|on my way', 'On my way|On it'),
]
# Auditioned zero-based HIRC Sound order in the hash-pinned bank. Do not
# infer these from adjacent lines, even in the same actor-mixer container.
SEAF = {
    435:(61,'I copy.'), 436:(150,'Yes, sir.'), 438:(3186,'Yes, sir.'),
    439:(413,'Roger that.'), 440:(679,'Order acknowledged.'), 441:(341,'I copy.'),
    443:(619,'It will be taken care of.'), 445:(1827,'Right away.'),
    453:(150,'Yes, sir.'), 454:(679,'Order acknowledged.'), 455:(61,'I copy.'),
    456:(3186,'Yes, sir.'), 457:(413,'Roger that.'), 459:(1827,'Right away.'),
    461:(1281,'Moving out.'), 462:(464,'On the way.'), 464:(341,'I copy.'),
    468:(1827,'Right away.'), 469:(464,'On the way.'), 470:(150,'Yes, sir.'),
    472:(619,'It will be taken care of.'), 477:(61,'I copy.'),
    566:(921,'Reporting.'), 567:(528,'Waiting for orders.'), 568:(2262,'Ready for battle.'),
    570:(595,'Ready.'), 574:(940,'Reporting.'), 575:(1134,'Scout trooper reporting.'),
    577:(538,'Weapons ready.'), 580:(291,'Awaiting instructions.'),
    584:(335,'Copy.'), 585:(1134,'Scout trooper reporting.'), 589:(528,'Waiting for orders.'),
    594:(2262,'Ready for battle.'), 595:(595,'Ready.'), 596:(921,'Reporting.'),
    1320:(2022,'Attack that target!'), 1321:(123,'Attack!'), 1326:(2585,'Aim! And fire!'),
    1327:(581,'Firing on the enemy.'), 1328:(1980,'Attack!'), 1333:(204,'Engaging.'),
    1334:(2064,'Firing.'), 1335:(676,'Attack!'), 1342:(4850,'Fire all weapons!'),
    1343:(3648,'Concentrate fire!'), 1344:(267,'Fire together!'), 1347:(2585,'Aim! And fire!'),
    1349:(123,'Attack!'), 1351:(5972,'Lay down suppressing fire!'), 1354:(2022,'Attack that target!'),
    1355:(4743,'Found the target!'),
}
EFFORT = {0:621, 1:176, 3:48, 5:383, 6:1270, 8:580, 12:806, 14:583}


def norm(text: str) -> str:
    return ' '.join(re.sub('[^a-z0-9 ]', '', text.lower()).split())


def catalog() -> tuple[list, list, dict]:
    plan = G.read(LIB/'voice-choice-plan.json')
    blob = (LIB/'library/catalog.json').read_bytes()
    G.require(G.sha(blob) == '01721f3a672a543d9709494730c62eae72e0039ab0ea42a6e6ef2784a5a8dbbe', 'Catalog drift')
    records = G.json.loads(blob)['records']
    G.require(len(records)==6723 and len({r['id'] for r in records})==6723, 'Bad inventory')
    choices = plan['fourConsistentCombatPersonaCandidates']
    G.require([x['sourcePersona'] for x in choices]==['AM1529','BA3412','CR6520','DT9811'], 'Persona drift')
    for r in records:
        spec = r['canonical']
        G.require(G.sha(Path(spec['path']).read_bytes()) == spec['sha256'], 'Bad source '+r['id'])
    pairs = G.read(LIB/'retained-sources/literal-target-candidates-v1.json')['literalCandidates']
    purge = G.read(LIB/'retained-sources/purge-trooper-v1/report.json')['records']
    G.require(len(pairs)==474 and len(purge)==324, 'Evidence drift')
    return records, choices, dict(catalogSha256=G.sha(blob), verifiedSources=len(records),
        excludedSilent=sum(r['audio']['digitalSilence'] for r in records),
        literalPairs=len(pairs), purgeEfforts=len(purge), deathTrooperIdentityProven=False)


def choose(text: str, pool: dict) -> tuple[str, list]:
    key = norm(text or '')
    # Same spelling can be an affirmation vs a compass cue, an attack vs a
    # rescue, or an alarmed shout vs a negative reply.
    if key in pool and key in {'move','i need to reload','enemy spotted','on my way',
                               'hold position','contact','engaging','reloading','yes','affirmative'}:
        return 'literal', pool[key]
    for category, pattern, lines in RULES:
        if re.fullmatch(pattern, key):
            return category, [i for line in lines.split('|') for i in pool.get(norm(line), [])]
    return '', []


def main() -> None:
    records, choices, evidence = catalog()
    stack = G.Stack('empire')
    changes, audit, used, rendered = {}, [], Counter(), {}

    def replace(m: int, index: int, category: str, text: str) -> None:
        record = records[index]
        src = record['sources'][0]
        persona = src['persona']
        # Fallen Order and TRP takes already contain helmet coloration. The
        # auditioned EAW scout, guard and ship officer assets are dry.
        dsp = 'preserve'
        if persona.startswith(('STR ', 'GRD ')):
            dsp = 'stormtrooper_helmet_comm'
        elif persona.startswith('STD '):
            dsp = 'orbital_comm'
        if index not in rendered:
            with wave.open(record['canonical']['path'], 'rb') as f:
                G.require(f.getsampwidth()==2 and f.getnchannels()==1, 'Unsupported source')
                samples = np.frombuffer(f.readframes(f.getnframes()), '<i2') / 32768.
                G.require(len(samples)==record['audio']['frames'], 'Short recording')
                rendered[index] = G.render(samples, f.getframerate(), dsp)
        changes[m] = rendered[index], dict(persona=persona, text=text, category=category,
            dsp=dsp, source=record['id'], sourceContext=src['contexts'], sourceIndex=index)
        used[index] += 1

    for slot, bid in G.RC.BANK_IDS.items():
        choice = choices[slot-1]
        allowed = set(choice['canonicalIds'])
        pool = defaultdict(list)
        for i,r in enumerate(records):
            src = r['sources'][0]
            if (r['id'] in allowed and src['persona']==choice['sourcePersona'] and
                    src['subtitle'] and not r['audio']['digitalSilence']):
                pool[norm(src['subtitle'])].append(i)
        for m in sorted(G.routes(stack.banks[bid])[0]):
            target = G.targets()[m]
            text = target['retainedNativeText']
            rule, options = choose(text, pool)
            old = (len(stack.audio[m])-64)/96000
            ref = target['retainedNativeAudioReference']
            budget = min(2.8, max(old, (ref or {}).get('duration',0)) + .35)
            fits = [i for i in options if records[i]['audio']['durationSeconds'] <= budget]
            if fits:
                i = min(fits, key=lambda j:(used[j],abs(records[j]['audio']['durationSeconds']-old), j))
                replace(m, i, rule, records[i]['sources'][0]['subtitle'].strip())
            audit.append(dict(slot=slot, media=m, native=text, budget=budget,
                              decision=rule if fits else 'timing' if options else 'retain'))
    for bid, mapping in [(G.SEAF, SEAF),(G.EFFORT, EFFORT)]:
        media = list(G.routes(stack.banks[bid])[0])
        for pos, item in mapping.items():
            index, text = item if bid==G.SEAF else (item,'[grunt]')
            m = media[pos]
            replace(m, index, 'seaf' if bid==G.SEAF else 'exertion', text)
            audit.append(dict(media=m, position=pos, decision='auditioned'))
    evidence['distinctRecordings'] = len(used)
    stack.stage(changes, audit, evidence)


if __name__ == '__main__':
    main()
