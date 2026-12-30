#!/usr/bin/env python3
"""midway-nx (2026-12-28): the effects' code finds its random generator and the "current effect" word through a name of the thread.

app/src/cpu/midway_effects.cpp runs effects on several cores. Their code uses two things there is one of in the game's memory, at a
fixed place each: the random generator (0x82890000 + 4200) and the effect being updated (0x82890000 - 700). They also step three counts
of living particles (+3460, +3464, -688). In the functions of the
effects (addresses 8249xxxx to 824Cxxxx and 824E6E90) and the copies made of them, the two offsets become midway::g_random_at and
midway::g_effect_at (app/src/cpu/midway_crew.h): 4200 and -700 for every thread but a helper. The counts the same way.

The random generator in every function of the game (2026-12-29): the helpers run units' turns too (midway_units.cpp). Everything the
game keeps behind it goes along, since all of it is reached from that one address: a second generator at +2504 and, at +5004, the byte
that says "in a physics step" and picks between the two.

The very last step of tools/post_codegen.py; --restore, the numbers put back, is its very first, so no other step sees the names.
  python tools/midway_thread_state.py --gen app/generated [--restore] [--check]
"""
import glob
import os
import re
import sys

import ranks

LIS = str(-32119 * 65536)
MARK = '// midway_thread_state\n#include "cpu/midway_crew.h"\n'
OLD_MARK = '// midway_thread_state\nnamespace midway { extern thread_local constinit int g_random_at, g_effect_at, g_count_a_at, g_count_b_at, g_count_c_at; }\n'
# The functions that change what several units use: one thread at a time while units' turns are shared (midway_units.cpp).
SHARED = {line.split()[0] for line in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'midway_shared_functions.txt'), encoding='utf-8')
          if re.match(r'8[0-9A-F]{7}\b', line)}
# The script engine and what binds it to the game: whoever enters it keeps the lock until its job ends.
SCRIPTS = range(0x8247F000, 0x82485000)
GUARD = '\tmidway::UnitsGuard units_guard(0x%su);  // midway_thread_state\n'
HOLD = '\tmidway::UnitsHold(0x%su);  // midway_thread_state\n'
# Functions with nothing to do when their list is empty: out before the lock.
EMPTY = {'821FCAE8': '\tif (midway::NoEntries(base, ctx.r3.u32)) return;  // midway_thread_state\n',
         '822DF2F0': '\tif (midway::NothingAsked(base, ctx.r3.u32)) return;  // midway_thread_state\n'}
# 8226DBA0, the water in a ship's rooms: only where it puts the ship in the common list.
PART = re.compile(r'(DEFINE_REX_FUNC\(sub_8226DBA0\) \{\n(?:(?!\n\}).)*?// bne cr6,0x8226dc34\n[^\n]*\n)(.*?__imp__sub_82244F28\(ctx, base\);[^\n]*\n|.*?\bsub_82244F28\(ctx, base\);[^\n]*\n)', re.S)
ENTER, LEAVE = '\tmidway::UnitsEnter(0x8226DBA0u);  // midway_thread_state\n', '\tmidway::UnitsLeave();  // midway_thread_state\n'
OLD_GUARD = re.compile(r'\t(?:midway::Units(?:Guard units_guard|Hold|Enter|Leave)|midway::ScriptLoaded|if \(midway::(?:NoEntries|NothingAsked|GetPosition|SceneList))[^\n]*// midway_thread_state\n')
# The line test against a ship's shape (sub_821F4A48) works in fixed memory, 0x827D22E0: a helper has its own.
LINE_LIS = str(-32131 * 65536)
LINE = re.compile(r'(= ([\w.]+)\.s64 \+ )8928;')
SHARED_START = re.compile(r'(?m)^(?:DEFINE_REX_FUNC\(|(?:\[\[[^\n]*?\]\] |BANJO_HOT_ROOT_SPEC )?static (?:inline )?void (?:inl|f|o)_)sub_([0-9A-F]{8})\b[^\n;]*\{\n')
IN = re.compile(r'8249[0-9A-F]{4}|824[A-C][0-9A-F]{4}|824E6E90')
# A function's first line: its own definition, or the copy the generator puts in a file for its callers (inl_sub_).
START = r'(?m)^(?=DEFINE_REX_FUNC\(|static inline void inl_sub_)'
NAME = re.compile(r'(?:DEFINE_REX_FUNC\(|static inline void inl_)sub_([0-9A-F]{8})\b')
RANDOM = re.compile(r'(= [\w.]+\.s64 \+ )4200;')
EFFECT = re.compile(r'((?:REX|BANJO_HOT)_(?:LOAD|STORE)_D_U32(?:_R)?\([\w.]+\.u32, )-700\b')


# Any other place that reads the "current effect" word by its fixed address: a helper would find the game thread's effect there.
# Three counts of living particles, each a load, a step of one and a store: a helper counts for itself, the game thread adds it up.
COUNTS = {'3460': 'midway::g_count_a_at', '3464': 'midway::g_count_b_at', '-688': 'midway::g_count_c_at'}
COUNT = re.compile(r'((?:REX|BANJO_HOT)_(?:LOAD|STORE)_D_U32(?:_R)?\(([\w.]+)\.u32, )(3460|3464|-688)\b')
LEFT = re.compile(r'(?<![\w.])([\w.]+)\.s64 = ' + LIS + r';\n(?:[^\n]*\n){0,3}?[^\n]*_D_U32(?:_R)?\(\1\.u32, -700\b')


# Script functions written out in C++ (midway_frame_cuts.cpp).
FAST = {'824CBEE8': '\tif (midway::SceneList(ctx, base)) return;  // midway_thread_state\n',
        '82300820': '\tif (midway::GetPosition(ctx, base)) return;  // midway_thread_state\n',
        '8248E810': '\tmidway::ScriptLoaded(ctx, base);  // midway_thread_state\n'}
PARTS = [0]
# What a line must hold for any of the patterns of change() to match: most lines, and most functions, hold none.
WORDS = re.compile(r'4200;|-700|8928;|346[04]|-688')


def restore(text):
    text = OLD_GUARD.sub('', text.replace(MARK, '').replace(OLD_MARK, '')).replace('midway::g_line_at', '8928').replace('midway::g_random_at', '4200').replace('midway::g_effect_at', '-700')
    for number, name in COUNTS.items():
        text = text.replace(name, number)
    return text


def guards(text):
    text, n = PART.subn(lambda m: m[1] + ENTER + m[2] + LEAVE, text)
    PARTS[0] += n
    return SHARED_START.sub(lambda m: m[0] + FAST.get(m[1], '') + (HOLD % m[1] if int(m[1], 16) in SCRIPTS else EMPTY.get(m[1], '') + GUARD % m[1] if m[1] in SHARED else ''), text)


def change(text, effects=True):
    """The offsets of one function's or copy's text whose base register was made by lis -32119 above it."""
    counts = [0, 0, 0, 0]
    if not WORDS.search(text):
        return text, counts
    out = []
    lines = text.split('\n')
    for i, line in enumerate(lines):
        if not WORDS.search(line):
            out.append(line)
            continue
        for k, (pattern, name) in enumerate(((RANDOM, 'midway::g_random_at'), (EFFECT, 'midway::g_effect_at'))):
            m = pattern.search(line)
            if not m or (k and not effects):
                continue
            if k == 0:
                source = re.search(r'= ([\w.]+)\.s64 \+ 4200;', line)[1]
                near = '\n'.join(lines[max(0, i - 400):i])
                if not re.search(re.escape(source) + r'\.s64 = ' + LIS, near):
                    continue
                line = pattern.sub(lambda m: m[1] + name + ';', line)
            else:
                line = pattern.sub(lambda m: m[1] + name, line)
            counts[k] += 1
        m = LINE.search(line)
        if m:
            made = re.compile(re.escape(m[2]) + r'\.[su](?:64|32) = (.*)')
            last = next((x for x in (made.search(l) for l in reversed(lines[max(0, i - 60):i])) if x), None)
            if last and last[1].startswith(LINE_LIS):
                line = LINE.sub(lambda m: m[1] + 'midway::g_line_at;', line)
                counts[3] += 1
        m = COUNT.search(line)
        if m and effects:
            made = re.compile(re.escape(m[2]) + r'\.[su](?:64|32) = (.*)')
            last = next((x for x in (made.search(l) for l in reversed(lines[max(0, i - 400):i])) if x), None)
            if last and last[1].startswith(LIS):
                line = COUNT.sub(lambda m: m[1] + COUNTS[m[3]], line)
                counts[2] += 1
        out.append(line)
    return '\n'.join(out), counts


def main():
    gen = sys.argv[sys.argv.index('--gen') + 1]
    back, check = '--restore' in sys.argv, '--check' in sys.argv
    total, files, left = [0, 0, 0, 0], 0, 0
    names = glob.glob(os.path.join(gen, 'renut_recomp.*.cpp'))
    if not names:
        sys.exit('midway_thread_state: no generated code in ' + gen)
    names += [f for f in glob.glob(os.path.join(gen, 'hot', 'n_*.h'))]
    for name in names:
        with open(name, encoding='utf-8', newline='') as f:
            was = f.read()
        text = restore(was)
        if not back:
            if name.endswith('.cpp'):
                parts = re.split(START, text)
                counts = [0, 0, 0, 0]
                for i, part in enumerate(parts):
                    m = NAME.match(part)
                    if m:
                        parts[i], c = change(part, bool(IN.fullmatch(m[1])))
                        counts = [a + b for a, b in zip(counts, c)]
                new = guards(''.join(parts))
                if new != text:
                    text = re.sub(START, lambda _: MARK, new, count=1)
                left += sum(len(LEFT.findall(part)) for part in parts if LIS in part and ', -700' in part)
            else:
                new, counts = change(text, bool(IN.search(os.path.basename(name))))
                new = guards(new)
                if new != text:
                    text = new.replace('#pragma once\n', '#pragma once\n' + MARK, 1) if '#pragma once\n' in new else MARK + new
            total = [a + b for a, b in zip(total, counts)]
        if text != was:
            files += 1
            if not check:
                with open(name, 'w', encoding='utf-8', newline='') as f:
                    f.write(text)
    total, left, parts = [sum(x) for x in zip(*ranks.gather(total))], sum(ranks.gather(left)), sum(ranks.gather(PARTS[0]))
    if check and files:
        sys.exit(f'midway_thread_state: {files} files are not as this step leaves them')
    print(f'midway_thread_state: {"restored" if back else f"{total[0]} random, {total[1]} current effect, {total[2]} counts, {total[3]} line tests"}, {files} files written')
    if left:
        sys.exit(f'midway_thread_state: {left} places still use the fixed "current effect" word')
    if not back and parts != 1:
        sys.exit(f'midway_thread_state: the list in 8226DBA0 was found {parts} times')
    if not back and (total[0] < 200 or total[1] < 10 or total[2] < 12 or total[3] < 8):
        sys.exit('midway_thread_state: fewer places than expected: the generated code changed its form')


main()
