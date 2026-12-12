"""Audit the torso-only camera classifier against a C06 MAIN receipt."""
import argparse
import json
from pathlib import Path
import re

from garment_audit import CAMERA, pins, require


def audit(receipt, header):
    source = header.read_text('utf8')
    body = source.split('int ecp_match_lego_torso(')[1].split('default:')[0]
    torso_ids = [s.lower() for s in re.findall(r'case 0x([0-9A-F]{16})ULL:',body)]
    registry = pins()
    expected = {p['unit'] for pieces in receipt['pieces'].values() for p in pieces
                if p['slot']==2 and p['unit'] in registry}
    require(len(expected)==len(torso_ids)==20 and expected==set(torso_ids),'camera torso membership')
    require(len(receipt['checks'])==15 and len(receipt['pieces'])==411,'incomplete selector coverage')
    cases = []
    for row in receipt['checks']:
        side = 'empire' if row['mode']=='empire' else 'clonedivers'
        items = row['items']

        def registered(uid):
            return uid in registry and items[uid]['nodes']==registry[uid]['node_count']

        collisions = []
        positive = []
        count = 0
        for selector,pieces in receipt['pieces'].items():
            for body_type in (0,1):
                worn = {p['unit'] for p in pieces if p['body_type'] in (3,body_type)}
                matches = {uid for uid in worn if registered(uid)}
                actual = sorted(matches & set(torso_ids))
                compact = {uid for uid in worn if uid in registry and registry[uid]['faction']==side}
                if not any(2<=p['slot']<=7 for p in pieces):
                    require(not actual,'helmet or cape activates compact camera')
                    continue
                count += 1
                require(len(actual)==int(bool(compact)),f'{selector} body {body_type} classification')
                if actual:
                    require(len(compact)==6 and actual[0] in compact,'incomplete compact body')
                    positive.append([selector,body_type,actual[0]])
                elif matches:
                    collisions.append([selector,body_type,sorted(matches)])
        require(count==270 and len(positive)==(14 if side=='empire' else 12),'body inventory')
        require(len(collisions)==(6 if side=='empire' else 0),'review changed collision set')
        cases.append(dict(mode=row['mode'],tier=row['tier'],bodyCases=count,compact=positive,
                          previousFalsePositives=collisions))
    return cases


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('receipt',type=Path)
    parser.add_argument('--header',type=Path,default=CAMERA)
    parser.add_argument('--out',type=Path,required=True)
    args = parser.parse_args()
    result = audit(json.loads(args.receipt.read_bytes()),args.header)
    args.out.write_text(json.dumps(result,indent=2)+'\n',encoding='utf8')
    print(sum(x['bodyCases'] for x in result),'body checks,',sum(len(x['compact']) for x in result),
          'compact,',sum(len(x['previousFalsePositives']) for x in result),'false positives excluded')
