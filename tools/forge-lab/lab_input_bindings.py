"""Reversible test-profile key alternatives for mouse actions.

Names follow Arrowhead's input configuration reference:
https://content.thehelldiversgame.com/help/inputs.md
Only used by the isolated lab; this is not a shipped game preference.
"""
import re


def keyboard_mouse_alternatives(original: str) -> str:
    groups = {'Avatar': [('Fire', 'j', 'MouseButtonLeft', 'R2', 'XboxRightTrigger'),
                         ('Aim', 'k', 'MouseButtonRight', 'L2', 'XboxLeftTrigger')],
              'Vehicle': [('FireDualWieldRight', 'j', 'MouseButtonLeft', 'R2', 'XboxRightTrigger'),
                          ('FireDualWieldLeft', 'k', 'MouseButtonRight', 'L2', 'XboxLeftTrigger')],
              'Menu': [('Select', 'j', 'MouseButtonLeft', 'Cross', 'XboxA')]}
    for group in groups:
        if re.search(r'^\s*'+group+r'\s*=\s*\{', original, re.MULTILINE):
            raise ValueError(f'Lab input profile already customizes {group}; refusing to replace it')
    result = [original.rstrip(), '\n// Isolated QA keyboard alternatives; restored after session.']
    for group, actions in groups.items():
        result.append(group+' = {')
        for action, key, mouse, ds, xbox in actions:
            trigger = 'Press' if group == 'Menu' else 'Hold'
            bindings = [('Mouse', mouse), ('PadDS', ds), ('PadXBOX', xbox), ('Keyboard', key)]
            if group == 'Menu': bindings += [('Keyboard', 'space'), ('Keyboard', 'enter')]
            result.append('\t'+action+' = [')
            for device, button in bindings:
                result.append(f'\t\t{{ device_type = "{device}" input_type = "Button" input = "{button}" trigger = "{trigger}" threshold = 0 }}')
            result.append('\t]')
        result.append('}')
    return '\n'.join(result)+'\n'
