"""A whole-program step on several shares of the tree at once.

A step that needs the whole program (who calls whom) still does nearly all its work function by function. Run by the browser
installer (installer/build/localize.js), such a step runs in every helper at the same time, each with its own share of the
shards and copies and with all the other files: it reads its share only, and gather() gives every helper what the others found.
All of them make the same gather() calls in the same order, and each ends with the same whole-program result.

Run any other way there is one share, the whole tree, and gather(x) is [x]: the step does what it did.
"""
import os
import pickle
import sys


def rank():
    return getattr(sys, 'ranks', (0, 1, None))[0]


def size():
    return getattr(sys, 'ranks', (0, 1, None))[1]


def gather(value):
    """Every share's value, in the shares' order."""
    _, count, exchange = getattr(sys, 'ranks', (0, 1, None))
    if count == 1:
        return [value]
    step = os.path.basename(sys.argv[0])
    got = [pickle.loads(x) for x in exchange(pickle.dumps((step, value), 5))]
    if any(name != step for name, _ in got):
        sys.exit('ranks: the shares are in different steps: ' + ', '.join(name for name, _ in got))
    return [value for _, value in got]


def union(values):
    return set().union(*gather(set(values)))


def merged(values):
    """The shares' dicts, whose keys are different, as one."""
    if size() == 1:
        return values
    out = {}
    for part in gather(values):
        out.update(part)
    return out


def merged_with(join, values):
    """The shares' dicts as one, join(a, b) for a key that several have."""
    if size() == 1:
        return values
    out = {}
    for part in gather(dict(values)):
        for key, value in part.items():
            out[key] = join(out[key], value) if key in out else value
    return out


def kept(name, make):
    """make(), kept for the steps that follow when this process runs a share: for what is read from the port's own sources, which
    no step changes."""
    if size() == 1:
        return make()
    store = sys.__dict__.setdefault('ranks_kept', {})
    if name not in store:
        store[name] = make()
    return store[name]


def mine(items):
    """This share's part of a list that every helper has (files to scan, say)."""
    return items if size() == 1 else sorted(items)[rank()::size()]
