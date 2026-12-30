"""midway-nx: the water's pixel shader reads the shadow map once instead of four times.

It weighs four neighbouring texels of the 3072x3072 shadow atlas itself: point samples at (u, v), (u + w, v), (u, v + w) and
(u + w, v + w), w = 1/3072 (pixel shader constant c255.w). textureGather gives the same four texels in one read. It is asked for at the
corner they share, (floor(3072 u) + 1) / 3072, so it cannot round to other texels.

    python -I tools/midway_water_gather.py FOLDER     (ps_04F9842B59F3D74F.glsl of tools/deko3d_glsl_opt.py's output, changed in place)
"""
import hashlib
import sys
from pathlib import Path

NAME = '04F9842B59F3D74F'
MARK = '// midway-nx: the shadow map in one read'
READS = {'_612': ('_248.zy', 'y'), '_683': ('_241.xy', 'w'), '_744': ('_241.zy', 'z'), '_805': ('_248.xy', 'x')}
# The translation the names above belong to: with another one this stops.
KNOWN = '3132fbec1e808d3ff4a425bcccd90b9c907424bfe3b38b87bd5dea148c2a7883'


def fix(text):
    if MARK in text:
        return text
    if hashlib.sha256(text.encode('utf-8')).hexdigest() != KNOWN:
        raise SystemExit('midway_water_gather: another translation of the shader; its names must be looked up again')
    for i, (name, (at, corner)) in enumerate(READS.items()):
        old = f'    vec4 {name} = texture(dk_tex_b2, {at});\n'
        if text.count(old) != 1:
            raise SystemExit(f'midway_water_gather: {name} is not where it was')
        new = f'    vec4 {name} = vec4(midway_shadow.{corner});\n'
        if not i:
            new = (f'    vec4 midway_shadow = textureGather(dk_tex_b2, (floor(_241.xy * 3072.0) + 1.0) * {1 / 3072!r}); {MARK}\n') + new
        text = text.replace(old, new)
    return text


def main():
    path = Path(sys.argv[1]) / f'ps_{NAME}.glsl'
    path.write_bytes(fix(path.read_bytes().decode('utf-8')).encode('utf-8'))
    print('midway_water_gather: 4 shadow reads made one')


if __name__ == '__main__':
    main()
