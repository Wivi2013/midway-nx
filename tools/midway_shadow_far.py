"""midway-nx: the game's shadow test for a surface beyond a shadow map's far end.

Its pixel shaders read the shadow maps' atlas four times and call a texel lit when `map > z`. A texel nothing was drawn in
holds the clear's 1.0, and a surface past the map's far end has z >= 1: `1.0 > 1.0` is false, so open water there is drawn as
if shaded. Here z is kept just under 1 (the largest float below it), so an empty texel is lit; every z below 1, and every
texel something was drawn in, compares as before.

    python -I tools/midway_shadow_far.py FOLDER     (the HLSL files of tools/switch_shaders.ps1's first pass, changed in place)
"""
import re
import sys
from pathlib import Path

FETCH = re.compile(r'^\s*(r\d+)\.[xyzw] = tfetch2D\(ShadowMap_Texture2DDescriptorIndex,', re.M)


def fix(text):
    fetched = set(FETCH.findall(text))
    if not fetched:
        return text, 0
    start = FETCH.search(text).start()
    pattern = re.compile(r'^(\s*r\d+\.xyzw = (' + '|'.join(sorted(fetched)) + r')\.xyzw > )(r\d+\.([xyzw])\4{3});', re.M)
    body, n = pattern.subn(r'\1min(\3, asfloat(0x3F7FFFFFu));', text[start:])
    return text[:start] + body, n


def main():
    changed = missed = 0
    for path in sorted(Path(sys.argv[1]).glob('ps_*.hlsl')):
        text = path.read_bytes().decode('utf-8')
        new, n = fix(text)
        if n:
            path.write_bytes(new.encode('utf-8'))
            changed += 1
        elif FETCH.search(text):
            missed += 1
            print(f'{path.name}: reads the shadow maps, no compare found')
    print(f'midway_shadow_far: {changed} shaders changed, {missed} left')


if __name__ == '__main__':
    main()
