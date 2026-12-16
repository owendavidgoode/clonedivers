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

# Alternatives transcribed from the pinned EAW and command-v1 recordings.
# Command aliases predate r65. A shared media ID does not prove the same action.
CAST = {
    'ack': {3705:'Yes, sir.',4419:'Yes, Commander.',4471:'Copy.',4559:'I copy.',
            3944:'Orders received.',3946:'Acknowledged.',3765:'As you command.',
            3896:'Yes, sir.',4637:'Affirmative.',4060:'Yes, Commander.',3013:'Right away.',
            4852:'With pleasure.',150:'Yes, sir.',61:'I copy.',3186:'Yes, sir.',413:'Roger that.',
            679:'Order acknowledged.',341:'I copy.',1827:'Right away.',619:'It will be taken care of.'},
    'report': {4529:'Awaiting destination.',2125:'Your orders?',3194:'What is the directive?',
               3996:'What is your request?',4389:'Awaiting further instruction.',4437:'At your command.',
               2997:'Awaiting orders.',3316:'Reporting in.',3766:'Reporting.',4205:'Awaiting orders.',
               4102:'Ready.',921:'Reporting.',528:'Waiting for orders.',2262:'Ready for battle.',
               595:'Ready.',940:'Reporting.',1134:'Scout trooper reporting.',538:'Weapons ready.',
               291:'Awaiting instructions.',335:'Copy.'},
    'advance': {1576:'Press forward! Keep them panicked!',3121:"Let's move out.",4416:"Let's go.",4476:'This way.',3091:'This way!',
                3253:'Proceeding.',4376:'Moving there now.',2242:'Come on, men, this way!',
                3139:'Squad, advance!',3941:'Proceeding.',4224:'Keep going!',3492:'Heading out.',
                4023:'Moving into position.',4057:"Let's go.",1281:'Moving out.',464:'On the way.'},
    'escort': {2084:'Got your back.',3130:'Right behind you.',4511:'Right with you.',
               4934:'Providing backup.',4370:"We'll cover you.",2325:'Lead the way.',
               2127:'Support order acknowledged.'},
    'hold': {2222:'Defending position.',4412:'Hold this position.',2115:'Standing guard.',
             3140:'Holding position.',2972:'Defending target.'},
    'attack': {3715:'Attacking target.',3716:'Attacking!',5091:'Moving to attack.',
               2164:'Open fire!',3157:'Attack that target!',3190:'Targeting!',3466:'Attacking target!',
               2645:'Targeting!',2878:'Pressing the attack!',3266:'Attacking!',
               2022:'Attack that target!',123:'Attack!',1980:'Attack!',204:'Engaging.',
               2064:'Firing.',676:'Attack!'},
    'patrol': {2089:'Scanning the area.',3473:'Watching for the enemy.',4516:'Scouting area.'},
    'contact': {3548:'Hostile sighted.',3117:'Target sighted.',72:'Hostile detected! Squad, approach!'},
    'rally': {4099:'For the Emperor!',656:'For victory and Empire!',845:'Fight for peace and the Empire!',
              1436:'For Empire and Emperor!',1776:'To victory! Failure is death!',
              1836:'We will bring security to the galaxy!'},
    'casualty': {614:'One of ours, dead! We’re losing troops!',731:'Imperial down! We’re losing troops!',
                 782:'Casualties! Keep moving!',2149:'Those who die today die heroes!'},
    'secure': {315:'Defend this area! Take positions!',2075:'Secure the area!'},
    'orders': {1615:'Squad, check in! Focus!'},
}

# Curated combat intent, restricted to the source persona for player events.
LINES = {
    'blast': 'Stand clear|Keep out of the way|Get out of the way|Out of the way|Duck|Watch out|Get down|Take cover|Get back|Move back|G-get back|Watch it|Step back|Heads up|Look alive|Be careful',
    'dry': 'Cover me|Give me some cover|I need cover|I need some cover|Give me cover|I need a second|I need some time|I need cover and time|Protect me|Cover me I need a second|I really need cover|I need a moment|I need a minute|I need some time Cover me|Im Im gonna need a second|Uh oh Im gonna need cover|Give me time|Lay down covering fire|Provide covering fire|Hold on I need cover',
    'injury': 'Someone help|Help|Help Help|Hurry and help me|Agh I need help|Please help|It hurts Help|Help me please|I need assistance|Help me now|Help me|Someone Please Help|Help Someone help|Someone Anyone Help|I cant fight anymore',
    'aid': 'Give me cover|I need a second|I need a moment|Cover me|Cover me I need a second|I need some time Cover me|Cover me while I do this|Gonna need a second|I need a minute|Im Im gonna need a second',
    'stim': 'Thats a stim',
    'regroup': 'Form up on me|Form up|Hey Come here|Get in here|Come here|You Come here',
    'hold': 'Hold position|Hold steady stormtroopers|Hold|Hold on|Stop',
    'negative': 'I cant do this|I I cant|I just cant|Not now|I cant',
    'cancel': 'Call it off',
    'thanks': 'Thank you|Thanks|Thanks for the help',
    'visibility': 'Stay alert|Be on your guard|Keep your eyes open|Watch your footing|Watch your step|Keep your guard up|Watch your backs|Watch your back|Keep your ears and eyes open',
    'reinforce': 'I need assistance|Requesting assistance|Someone help|Help me|Come and assist|Someone Anyone Help|I need some help',
    'strike': 'Stand clear|Keep out of the way|Get out of the way|Get back|Get away|Take cover|Watch yourselves|Take evasive action|Watch out|Get down|Heads up',
    'recover': 'I wont back down|I can do this|Ive got this|We wont be routed|I wont let up',
    'incoming': 'Adversary inbound|Enemy approaching|Enemy closing in|Hostile approaching|Incoming threat|Hostile get ready|Eyes up|Look alive|Heads up|Enemy contact|Ah Enemy|Enemy Enemy here|Be on your guard|Be careful',
    'air': 'Enemy above|Enemy above us|Enemy is above us|Enemy located above us|Enemy Look up|Eyes up|Heads up|Look Up there|Look Above us',
    'post': 'Target spotted|Target acquired|Enemy located|Enemy Enemy here|Enemy spotted|Got a hostile|Eyes over there|Contact|Enemy contact|Found the target|Contact on target|Ah Enemy',
    'area': 'Something over there|Something moving over there|I saw something move|Movement|Movement ahead|I think I saw something|Eyes over there|Did you see that|Did you see that too|Something is over there|Did you see movement',
    'found': 'Did you see that|Did you see that too|Something over there|Can you see that|I think I saw something|Eyes over there',
    'collect': 'Got it|I got it|Got I got it|I got this|Yes Alright Got it',
    'secure': 'Its over|Good work guys|We we made it|I I think we won|I I made it|Nice work The Empire will be happy',
    'rally': 'Come on|Here we go|Moving to engage|Time to work|On mission|On task|Here I go|Lets do this|Its go time look alive|Im ready for whatever awaits|We wont be routed|We have to win|This is it|Time to fight|Lets end this|I got this|Well win easy|Im sure well beat you',
    'suppress': 'Lay down covering fire|Provide covering fire|Focus your fire|Steady Concentrate fire|Fire at will|Target and fire|Aim Fire|Squad Fire|Fire|Open fire|Blast em|Fire on the enemy|Keep your distance and fire',
}
DEEP = [
    ('blast',r'grenade|(throwing|throw in|growing) grenade|fire in the hole|hell ?bomb armed.*|help bomb armed.*|orbital (incoming|inbound)|airstrike inbound'),
    ('dry',r'im out|out(ta| of) ammo|i need ammo|no mag|(?:max|mag|next|canisters?|catastrous|catastrys|tack ?packs?|tech ?packs?|techpaks|techpax|tack back) empty|packs out|last reload|less reload|team reload required|i need a team reload'),
    ('reload',r'lets reload|tim reload required|gotta swap (ice|guys)|new (mac|canister|candister)|we(re)? loading|go reload|need fresh ice|got it reload|stopping internal cooling element'),
    ('injury',r'im hit .*|.*(blood|bleed|injured arm|limping|broken leg|dying).*|i need (a )?(stamps|stams|stems?|steps|stims?)|out of (stems|stims)|outta stems'),
    ('aid',r'.*(patch up|touch up|batch up|fix this liberty|catch up this leg).*|ill reload you|reloading you|performing assisted reload'),
    ('stim',r'a little sh(ot of|uttle) liberty|liberty heal me'),
    ('regroup',r'follow me|on my position|regroup'),
    ('hold',r'hold position|wait|stay here'),
    ('negative',r'negative|not engaging|dont need it'),
    ('cancel',r'cancel that|never mind'),
    ('thanks',r'thank you|thanks'),
    ('visibility',r'(decreas(ed|e) visibility|this ability decreasing|visibility decreasing).*'),
    ('reinforce',r'calling in reinforcements|reinforcing'),
    ('strike',r'orbitally inbound|calling in (an )?orbitals? strike|sending in an eagle|calling in an eagle'),
    ('recover',r'injury what injury|no pain no freedom'),
    ('incoming',r'(bug|buck) tunnel breach|illuminate teleporting in|enemy reinforcements.*|ambush'),
    ('air',r'drop ships|aerial enemy|dropship'),
    ('post',r'((bug|bot|but|squid|enemy|bought) (out ?post|hive|hole|warp gate|fabricator)( spotted)?( prepare to exterminate| look alive)?|enemy emplacement|walker|sniper|enemy turret)'),
    ('area',r'local fauna|.*(wildlife|harmless animal|armless animal).*'),
    ('found',r'(i )?found something|theres something here'),
    ('collect',r'.*(sample collected.*|got a sample|sample acquired|artifact (acquired|collected)|samples? secured|uranium acquired|package acquired|ive got the package|crystallized .* acquired|legendarium acquired|saffron harvested)'),
    ('secure',r'objective complete|area clear|sector secure|done|i win'),
    ('rally',r'(another diver for the (cause|cost)|democracy (has landed|is landed|conquers all|for all|needs me)|hel[l ]*diver reporting (for duty|to the front)|liberty( will prevail)?|whatever it takes|freedom|for super earth|my life for superearth|not today|weapons ready|ready to liberate)'),
    ('suppress',r'have a taste of democracy|howd you like to taste the freedom|freedom requires firepower|take this'),
]

# Half-open ranges in the pinned r65 HIRC order. These are reviewed gameplay
# intents, not claims that every old recording was appropriate to its event.
SQUAD = {
    'reload': [(0,23)],
    'blast': [(132,158),(1173,1205),(1205,1237)],
    'orders': [(1686,1726)],
    'redirect': [(158,183)],
    'secure': [(217,218),(227,228)],
    'alert': [(501,528),(1017,1048)],
    'rally': [(1121,1173),(1237,1273),(1297,1317),(1363,1451),(1481,1521)],
    'taunt': [(264,275),(287,326),(385,415),(673,700),(700,733),(1273,1297),(1904,1944)],
    'contact': [(354,385)],
    'ack': [(435,481)], 'report': [(563,599)],
    'casualty': [(599,643)], 'kill': [(733,799)],
    # 846..934 mixes emote wins, losses and draws. Only use auditioned wins.
    'victory': [(846,847),(862,863),(910,911)],
    'patrol': [(1048,1080)],
    'attack': [(1317,1363),(1593,1625)],
    'advance': [(1451,1481)],
    'cover': [(1521,1561),(1726,1774),(1872,1904)],
    'distress': [(1840,1864),(1944,1976),(1976,2008)],
}
SQUAD_TEXT = {
    'reload': LINES['dry']+'|Gotta reload|Reloading|I need to reload|Just give me a second|Watch my back|C-cover me|I just need a second|I cant do this without cover',
    'blast': LINES['blast']+'|Incoming|Get out of here|Watch yourselves|Get away|Back off|Keep away|Stay away|Keep your distance|Look out|Watch out Get to cover|Whoa Watch it|Keep out of the way|Get back|Out of the way',
    'orders': 'Be ready to mobilize on my command|Form up|Form up on me|Keep formation|Move in|Check our perimeter|Take positions|Reposition',
    'redirect': 'Heading out|Move Move|Keep moving|Come on|Move in|On my way|Reposition|Target acquired|On target|Tracking target',
    'secure': 'Ensuring the area is secure|Checking the perimeter',
    'rally': LINES['rally']+'|Be ready for a fight|We have to win|We need to take it down|Be ready|Come on|Look alive|Dont get careless|Dont be next|Keep moving|Keep formation|Hold steady stormtroopers|Dont stop moving|Hope youre ready|We have gained the advantage|Ive got this|Keep focus|Shoot and move',
    'contact': LINES['incoming']+'|Enemy spotted|Enemy located|Contact|Target spotted|Target acquired|Got a hostile|Found the target|Eyes over there|Movement ahead|Confirm movement|Someone ahead|Ive got a contact|Movement|Contact on target|Breaks over|Enemy Enemy here|Tracking the enemy|Tracking target|Movement Hold for confirmation',
    'ack': 'A-alright|Acknowledged|Affirmative|Alright|Confirmed|Copied loud and clear|Copy that|Copy|Got it|Got I got it|Heard that|Heard you|I copy you|I copy|I got it|I got this|I have heard you|I hear you|I see|I understand|I I hear you|Loud and clear|Noted|Oh Okay|Okay then|Okay okay|Okay|On it|On mission|On my way|On task|Point taken|Right|Roger that|Solid copy|Sure|Thats right|U-understood|Understood|Yes|You got it|Yes Alright Got it',
    'report': 'Be ready|Ready for action|Im ready for whatever awaits|Lets do this|Here we go|Time to work|On mission|On task|On my way|I hear you|I copy|On it|We wont be routed|Ready to engage|Loud and clear',
    'casualty': 'Ally down|Man down|Squadmate down|Stormtrooper KIA|Stormtrooper down|Thats a stormtrooper down|Thats an ally down|Thats another ally down|Were losing men|Were taking losses|Well get you for that|Well make you pay|Were gonna make you pay|Ill make you regret that|Dont be next|Just dont be next|Thats a blow to morale|Ill have to pick up the slack',
    'kill': LINES['secure']+'|Ha I did it|I did it|I cant believe we got it|We took it out|Yeah|Another kill|Did I kill it|Enemy forces now one weaker|Eradicated this enemy|Exterminated|Got a kill|Ha yeah Die|Ha that was easy|I cant believe we got it|I got it I got it|I hope it doesnt get up|I hope its really dead|I killed it|I I killed it|Is it dead|Is it really dead|Is that thing dead|Its down|Its dead|Killed it|Killed that thing|Please stay down|Target down|Target down Repeat target down|Target has been killed|That ones down|Thats a kill|Thats one less to worry about|Too easy|Took it down|We got it|We killed it|We took it out',
    'victory': 'I guess I won Heh|I I think I won|I did it|Ha I did it|Yeah',
    'alert': LINES['visibility']+'|Watch it|Hold steady stormtroopers|Watch yourselves|Heads up|Get down|Stay in formation|Take cover|Take evasive action|Keep your heads down|Keep focus|Be careful|Look alive|Watch out',
    'patrol': 'Attempting to locate hostiles|Check our perimeter|Checking our perimeter|Checking the perimeter|Combing the area|Ensuring the area is secure|Eyes on me checking for targets|Fan out and search|Going on patrol|Gonna take a look around|Guess its my turn to check|Heading out|Ill go check it out|Ill look this way|Ill take a look|Initiating a search in this sector|Keep your ears and eyes open|Spread out|Better get a closer look|Be on your guard|At ease Ill see what it is|I saw something move|Taking a look',
    'attack': LINES['suppress']+'|Shoot and move|Shoot the target|Take the shot|Fire together|Priority target Fire|Aim And fire|Concentrate fire|Fire all weapons|Lay down suppressing fire|Attack the enemy|Attacking enemy|Attacking the enemy|Blast em|Dodge this|Firing on the enemy|Firing|Get em|Heads down Taking a shot|Ive got a shot|Ive got an opening|I Im firing|Launching attack|On target|Shooting at the target|Take that|Taking aim|Taking the shot|Tracking target|Engaging|Moving to engage|Engaging the enemy|Attacking the target|Keep firing',
    'advance': 'Move|Move Move|Move it|Keep moving|Dont stop moving|Alright lets move out|Move up already|Move in|Move in on it|In pursuit|On my way|Heading out|Attempting pursuit|Engaging in pursuit|Im after the enemy|Pursuing the enemy|Tracking the enemy|Moving to engage|Charging to the enemys position|Come on|Converge on the target',
    'cover': LINES['dry']+'|C-cover me|I cant do this without cover|Give me cover Let me handle this|Provide cover Give me time|I can do this if you just cover me|Watch my back|Cover Now|Cover Over here|Keep your heads down|Watch out Get to cover|Take cover|Get down|Hold position|Keep formation|Watch your fire|Watch your back|Watch yourselves',
    'distress': LINES['injury']+'|Help Heeeeelp|Help Heeeeeelp|Please Assist|Come and assist|Get over here and help|Assist me|Requesting assistance|Someone Anyone|I cant do this by myself|I cant keep doing this|I cant do this|I dont wanna die|Im gonna die',
}


def hierarchy(bank: bytes) -> list[tuple[int,int]]:
    """Voice variant and parent intent from v154 Sound -> mixer -> mixer -> mixer."""
    parents = {}
    sounds = []
    for kind, identity, body in G.objects(G.RB.chunks(bank)[b'HIRC']):
        if kind in (2,7):
            parents[identity] = int.from_bytes(body[26:30] if kind==2 else body[8:12], 'little')
        if kind==2:
            sounds.append(identity)
    return [(parents[parents[i]],parents[parents[parents[i]]]) for i in sounds]


def squad_map(records: list, pool: dict, used: Counter, bank: bytes, audio: dict) -> dict:
    media = list(G.routes(bank)[0])
    groups = hierarchy(bank)
    G.require(len(set(b for a,b in groups))==64, 'SEAF mixer drift')
    selected = {}
    texts = {i:t for lines in CAST.values() for i,t in lines.items()}
    roles = defaultdict(Counter)
    for category, spans in SQUAD.items():
        candidates = list(CAST.get(category,{}))
        if category=='taunt':
            candidates += [i for i,r in enumerate(records) if '_self_taunting_' in r['sources'][0]['contexts'][0]
                           and r['sources'][0]['subtitle'] and not re.search('jedi|traitor|insurgent|him',r['sources'][0]['subtitle'],re.I)]
        else:
            candidates += [i for line in SQUAD_TEXT[category].split('|') for i in pool.get(norm(line),[])]
        if category=='orders':
            candidates += list(CAST['hold'])
        if category=='redirect':
            candidates += [i for i in CAST['advance'] if i!=1576]
        if category=='report':
            candidates += list(CAST['escort'])
        for lo,hi in spans:
            G.require(len({b for a,b in groups[lo:hi]})==1, 'SEAF group boundary drift')
            for pos in range(lo,hi):
                old = (len(audio[media[pos]])-64)/96000
                voice = roles[groups[pos][0]]
                def score(i: int) -> tuple:
                    src = records[i]['sources'][0]
                    seconds = records[i]['audio']['durationSeconds']
                    return (used[i],-voice[src['persona']],abs(seconds-old),i)
                fits = [i for i in candidates if .22 <= records[i]['audio']['durationSeconds'] <= min(3.4,old+.65)]
                if fits:
                    index = min(fits,key=score)
                    src = records[index]['sources'][0]
                    used[index] += 1
                    voice[src['persona']] += 1
                    selected[pos] = (index, texts.get(index) or src['subtitle'].strip(),category)
    return selected

# Community group IDs are pinned by the native target catalog. Avoid replacing
# prefetched environmental loops, coughing, relief or breathing with grunts.
PLAYER_EFFORT = {
    '5':'heavy', '7':'hit', '9':'strain', '10':'throw', '11':'land',
    '12':'hit', '13':'hit', '14':'heavy', '15':'death', '17':'jump',
    '22':'strain', '23':'impact', '24':'jump', '24.5':'land','26':'jump',
}
# r65 Mission_SEAF_Exertions has 15 parent mixers with eight variants each.
# Leave sustained screams, breathing loops and coughs intact.
SEAF_EFFORT = {
    24342520:'hit',164952642:'hit',224032099:'jump',310964079:'impact',
    521216852:'strain',584240488:'death',836951944:'heavy',937071174:'throw',
    944416693:'land',1040592233:'impact',
}
EFFORTS = {
    'hit': ('fight_take_sml','force_pushed'),
    'impact': ('force_pushed','fight_take_sml','force_hold_struggle'),
    'strain': ('force_hold_struggle','fight_take_sml'),
    'jump': ('dodge_sml','dodge_lrg','fight_give_sml'),
    'land': ('dodge_sml','dodge_lrg','fight_give_sml'),
    'throw': ('fight_give_sml','fight_give_med','fight_give_lrg'),
    'heavy': ('fight_give_lrg','fight_give_med','fight_give_sml'),
    'death': ('death_saber','death_blaster_cannon'),
}


def samples(record: dict) -> tuple[np.ndarray,int]:
    with wave.open(record['canonical']['path'],'rb') as f:
        G.require(f.getsampwidth()==2 and f.getnchannels() in (1,2), 'Unsupported source')
        raw = np.frombuffer(f.readframes(f.getnframes()), '<i2')
        x = raw.reshape(-1,f.getnchannels()).mean(axis=1)/32768.
        G.require(len(x)==record['audio']['frames'], 'Short recording')
        return x, f.getframerate()


def shape(x: np.ndarray) -> np.ndarray:
    """Relative attack, sustain and decay energy, plus peak-to-RMS ratio."""
    parts = np.array([np.sqrt(np.mean(chunk**2)) for chunk in np.array_split(x,8)])
    return np.append(parts/max(parts.max(),1e-6), np.max(abs(x))/max(np.linalg.norm(parts),1e-6))


def assign_efforts(records: list, choices: list, stack, native: dict, used: Counter):
    sources = {}
    for i,r in enumerate(records):
        src = r['sources'][0]
        if not src['contexts'][0].startswith('vo_eff_') or r['audio']['digitalSilence']:
            continue
        kind = src['contexts'][0].rsplit('_',2)[0][7:]
        x,hz = samples(r)
        if hz==48000 and len(x)>=5760 and np.max(abs(x))>.01:
            sources[i] = kind,len(x)/hz,shape(x)
    selected = {}
    for bid in (G.STANDARD,G.EFFORT):
        bank = stack.banks[bid]
        groups = hierarchy(bank) if bid==G.EFFORT else None
        if groups:
            G.require(len({b for a,b in groups})==15,'Effort group drift')
        for pos,(m,row) in enumerate(G.routes(bank,bid)[0].items()):
            group = groups[pos][1] if groups else native.get(m,{}).get('authorGroup')
            category = (SEAF_EFFORT if groups else PLAYER_EFFORT).get(group)
            if not category or not row['events']:
                continue
            slot = None if groups else native[m]['voiceSlot']
            allowed = None if groups else set(choices[slot-1]['canonicalIds'])
            rate,x = G.wem(stack.audio[m],row['plugin'])
            old = len(x)/rate
            if old>1.6 or old<.13:
                continue
            envelope = shape(x)
            scores = []
            for i,(kind,dur,profile) in sources.items():
                if kind not in EFFORTS[category] or allowed is not None and records[i]['id'] not in allowed:
                    continue
                if not .52*old <= dur <= min(old+.22,1.65*old):
                    continue
                cost = abs(np.log(dur/old)) + .27*np.linalg.norm(profile-envelope)
                cost += .085*EFFORTS[category].index(kind)
                scores.append((cost + .85*used[i],i))
            if scores:
                _,index = min(scores)
                used[index] += 1
                selected[m] = (index,category,slot,group,pos)
    return selected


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
    for category, pattern in DEEP:
        if re.fullmatch(pattern,key):
            lines = LINES[category] if category!='reload' else LINES['dry']+'|Reloading|I need to reload'
            return category,[i for line in lines.split('|') for i in pool.get(norm(line),[])]
    return '', []


def effort_caption(category: str) -> str:
    return {'death':'[death gasp]','hit':'[pain grunt]','impact':'[pain grunt]'}.get(category,'[grunt]')


def main() -> None:
    records, choices, evidence = catalog()
    profiles = defaultdict(lambda:defaultdict(list))
    pool_all = defaultdict(list)
    for i,r in enumerate(records):
        src = r['sources'][0]
        if src['family']=='Fallen Order' and src['subtitle']:
            profiles[src['persona']][src['subtitle']].append(i)
            if not r['audio']['digitalSilence']:
                pool_all[norm(src['subtitle'])].append(i)
    evidence['distinctSubtitles'] = {p:len(lines) for p,lines in profiles.items()}
    evidence['roleAlternatives'] = {p['sourcePersona']:len(p['canonicalIds'])
        for p in G.read(LIB/'voice-choice-plan.json')['broaderSourceRoleAlternatives']}
    evidence['commandRecordings'] = len(G.read(LIB/'retained-sources/command-v1/catalog.json')['clips'])
    evidence['commandCaution'] = 'Admiral media aliases do not match current mission dialogue. Use only auditioned squad barks.'
    targets = G.read(LIB/'mapping/v2/current-native-targets.json')['targets']
    native = {t['mediaId']:t for t in targets if t['bankFamily']=='player_nonverbal_shared'}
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
        elif persona.startswith('STD ') or src['family']=='Released command mod':
            dsp = 'orbital_comm'
        if index not in rendered:
            rendered[index] = G.render(*samples(record),dsp)
        changes[m] = rendered[index], dict(persona=persona, text=text, category=category,
            dsp=dsp, source=record['id'], sourceContext=src['contexts'], sourceIndex=index)
        if m in G.targets():
            used[index] += 1

    for slot, bid in G.RC.BANK_IDS.items():
        choice = choices[slot-1]
        allowed = set(choice['canonicalIds'])
        pool = defaultdict(list)
        for i,r in enumerate(records):
            src = r['sources'][0]
            if (r['id'] in allowed and src['persona']==choice['sourcePersona'] and
                    src['subtitle'] and not r['audio']['digitalSilence'] and
                    'enemyai_killed' not in src['contexts'][0]):
                pool[norm(src['subtitle'])].append(i)
        for m in sorted(G.routes(stack.banks[bid])[0]):
            target = G.targets()[m]
            text = target['retainedNativeText']
            rule, options = choose(text, pool)
            old = (len(stack.audio[m])-64)/96000
            ref = target['retainedNativeAudioReference']
            budget = min(3.4, max(old, (ref or {}).get('duration',0)) + (.35 if rule=='target' else .65))
            fits = [i for i in options if records[i]['audio']['durationSeconds'] <= budget]
            if fits:
                i = min(fits, key=lambda j:(used[j],abs(records[j]['audio']['durationSeconds']-old), j))
                replace(m, i, rule, records[i]['sources'][0]['subtitle'].strip())
            audit.append(dict(slot=slot, media=m, native=text, budget=budget,
                              decision=rule if fits else 'timing' if options else 'retain'))
    groups = hierarchy(stack.banks[G.SEAF])
    squad = squad_map(records,pool_all,used,stack.banks[G.SEAF],stack.audio)
    for pos,m in enumerate(G.routes(stack.banks[G.SEAF])[0]):
        if pos in squad:
            i,text,category = squad[pos]
            replace(m,i,'seaf_'+category,text)
        audit.append(dict(media=m,position=pos,variant=groups[pos][0],mixer=groups[pos][1],
                          decision=changes[m][1]['category'] if m in changes else 'retain'))
    efforts = assign_efforts(records,choices,stack,native,used)
    for m,(i,category,slot,group,pos) in efforts.items():
        replace(m,i,'effort_'+category,effort_caption(category))
        changes[m][1].update(slot=slot,group=group)
    for bid in (G.STANDARD,G.EFFORT):
        for pos,m in enumerate(G.routes(stack.banks[bid],bid)[0]):
            audit.append(dict(media=m,position=pos,bank=f'{bid:016x}',
                              decision=changes[m][1]['category'] if m in changes else 'retain'))
    evidence['distinctRecordings'] = len(rendered)
    evidence['sourceFamilies'] = Counter(records[i]['sources'][0]['family'] for i in rendered)
    evidence['targetRows'] = len(audit)
    evidence['distinctByCategory'] = {
        category:len({info['source'] for _,info in changes.values() if info['category']==category})
        for category in sorted({info['category'] for _,info in changes.values()})}
    evidence['seafEffortPersonas'] = Counter(
        records[i]['sources'][0]['persona'] for i in sorted({i for i,kind,slot,*_ in efforts.values() if slot is None}))
    G.output('empire').parent.mkdir(parents=True,exist_ok=True)
    G.save(G.output('empire').parent/'source-subtitles.json',profiles)
    stack.stage(changes, audit, evidence)


if __name__ == '__main__':
    main()
