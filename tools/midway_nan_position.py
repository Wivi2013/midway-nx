"""midway-nx: triangles with a vertex that has no place are left out, as the Xbox 360's GPU and the PC's leave them out.

The game now and then draws an object whose matrices or vertices give a position that is not a number, into every shadow map. The
Switch's GPU may still draw such a triangle, and the shadow casters' pixel shaders write clamp(NaN) = 0, the nearest depth: a solid
patch in the map, under which all water is dark (the triangle in shadow maps 1-3 of the console's report_3, 2026-12-28).

  the casters' vertex shaders (CASTERS only: the others stay as they are): a position with a component that is NaN or infinite, or
                  whose w is 0, becomes (0, 0, 0, -1e30). Clipping cuts the triangle back to its good corners: nothing is left of it.
                  The depth that goes to the pixel shader becomes NaN there as well
  pixel shaders that write a depth: a NaN depth is written as 1, the farthest, which the depth test drops. No `discard`: the first form of
                  this fix had one in every shadow pixel (and the test in all 85 vertex shaders), and the console's GPU took about
                  10 ms a frame more (2026-12-28)

    python -I tools/midway_nan_position.py FOLDER     (the *.glsl of tools/deko3d_glsl_opt.py's output, changed in place)
"""
import re
import sys
from pathlib import Path

WRITE = re.compile(r'^(\s*)gl_Position = (\w+);$', re.M)
DEPTH = re.compile(r'gl_FragDepth = clamp\(clamp\(DK_IN_in_var_TEXCOORD0\.([xz]), 0\.0, 1\.0\), 0\.0, 1\.0\);')
CASTER = re.compile(r'^(\s*)(if \(\(g_banjoVsOutputs & 1u\) != 0u\) \{ out_var_TEXCOORD0 = .*)$', re.M)
CASTERS = {'84BBA38C659714AB', 'D8F00F8175829239', '8D7BC753AB61E7AD', '2BC5E5245F5A7F65', '8DE9C3DC0AEE6FCE'}
MARK = '// midway-nx: no position'


def vertex(text):
    if MARK in text:
        return text, 0
    e = '0x7f800000u'
    # the sum's exponent is all ones when any of the four is NaN or infinite
    text, n = WRITE.subn(
        lambda m: f'{m.group(0)}\n{m.group(1)}bool midway_bad = (floatBitsToUint(dot(abs({m.group(2)}), vec4(1.0))) & {e}) == {e}'
                  f' || {m.group(2)}.w == 0.0; {MARK}\n'
                  f'{m.group(1)}if (midway_bad) {{ gl_Position = vec4(0.0, 0.0, 0.0, -1e30); }}', text)
    text, c = CASTER.subn(lambda m: f'{m.group(0)}\n{m.group(1)}if (midway_bad && (g_banjoVsOutputs & 1u) != 0u) '
                                    '{ out_var_TEXCOORD0 = vec4(uintBitsToFloat(0x7fc00000u)); }', text)
    if n != 1 or c != 1:
        raise SystemExit(f'midway_nan_position: {n} positions and {c} depth outputs in a caster')
    return text, n


def pixel(text):
    if MARK in text:
        return text, 0
    # the GPU's clamp makes 0 of NaN, so the depth is clamped from the far side
    return DEPTH.subn(lambda m: f'gl_FragDepth = 1.0 - clamp(1.0 - DK_IN_in_var_TEXCOORD0.{m.group(1)}, 0.0, 1.0); {MARK}', text)


def main():
    vs = ps = 0
    for path in sorted(Path(sys.argv[1]).glob('*.glsl')):
        text = path.read_bytes().decode('utf-8')
        if path.name.startswith('vs_'):
            if path.name[3:19] not in CASTERS:
                continue
            new, n = vertex(text)
            vs += n
        else:
            new, n = pixel(text)
            ps += n
            if 'gl_FragDepth' in text and MARK not in new:
                raise SystemExit(f'{path.name}: writes a depth in a way this does not know')
        if n:
            path.write_bytes(new.encode('utf-8'))
    print(f'midway_nan_position: {vs} caster vertex shaders changed, {ps} pixel shaders')


if __name__ == '__main__':
    main()
