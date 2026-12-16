#!/usr/bin/env python3
"""
MOD: languages - writes port/src/modjpntext.c: the JPN version's text code
(src/game/game_1531a0.c as VERSION_JPN_FINAL builds it) for Japanese in the
NTSC build (pd.jpn-final.z64 in the data folder, Options > Video > Language,
from the next start: modlang.c).

The functions of game_1531a0.c the JPN version has otherwise (and the ones only
it has) are written again with "Jpn" after their names; game_1531a0.c's call
them while the language is Japanese. The file's variables they use are the
NTSC build's (extern), the ones only the JPN version has are defined here. The #if parts are decided for VERSION_JPN_FINAL (those it can't
decide stay as they are), and VERSION is VERSION_JPN_FINAL in the file, for
the macros (LINEHEIGHT...).

Usage: tools/mkjpntext.py (writes port/src/modjpntext.c and prints the
functions game_1531a0.c has to hand over)
"""
import os, re, sys



VERS = {'VERSION_NTSC_BETA': 0, 'VERSION_NTSC_1_0': 1, 'VERSION_NTSC_FINAL': 2,
        'VERSION_PAL_BETA': 3, 'VERSION_PAL_FINAL': 4, 'VERSION_JPN_FINAL': 5}

class Unknown(Exception):
    pass

def evaluate(expr, defs, undefs):
    e = expr
    e = re.sub(r'//.*$', '', e)
    e = re.sub(r'/\*.*?\*/', '', e)
    def dfn(m):
        n = m.group(1)
        if n in defs: return ' 1 '
        if n in undefs: return ' 0 '
        raise Unknown(n)
    e = re.sub(r'defined\s*\(\s*(\w+)\s*\)', dfn, e)
    e = re.sub(r'defined\s+(\w+)', dfn, e)
    def ident(m):
        n = m.group(0)
        if n in VERS: return str(VERS[n])
        if n in defs: return str(defs[n])
        if re.match(r'^\d', n): return n
        raise Unknown(n)
    e = re.sub(r'\b[A-Za-z_]\w*\b', ident, e)
    e = e.replace('&&', ' and ').replace('||', ' or ')
    e = re.sub(r'!(?!=)', ' not ', e)
    return bool(eval(e))

def resolve(lines, defs, undefs):
    """Removes the #if branches decided by defs/undefs; keeps the others as they are."""
    out = []
    # stack entries: (known, active_parent, taken, current, keep_directive)
    stack = []
    def active():
        return all(s['cur'] for s in stack if s['known'])
    for line in lines:
        s = line.strip()
        m = re.match(r'#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)', s)
        if not m:
            if active():
                out.append(line)
            continue
        kw, rest = m.group(1), m.group(2).strip()
        if kw in ('if', 'ifdef', 'ifndef'):
            try:
                if kw == 'ifdef':
                    val = evaluate('defined(%s)' % rest.split()[0], defs, undefs)
                elif kw == 'ifndef':
                    val = not evaluate('defined(%s)' % rest.split()[0], defs, undefs)
                else:
                    val = evaluate(rest, defs, undefs)
                stack.append({'known': True, 'cur': val, 'taken': val, 'emitted': False})
            except Unknown:
                stack.append({'known': False, 'cur': True, 'taken': False, 'emitted': True})
                if active():
                    out.append(line)
        elif kw == 'elif':
            top = stack[-1]
            if top['known']:
                if top['taken']:
                    top['cur'] = False
                else:
                    try:
                        val = evaluate(rest, defs, undefs)
                        top['cur'] = val
                        top['taken'] = val
                    except Unknown:
                        # turns into an unknown #if from here on
                        top['known'] = False
                        top['cur'] = True
                        stack_active = all(x['cur'] for x in stack[:-1] if x['known'])
                        if stack_active:
                            out.append(line.replace('#elif', '#if', 1))
                        top['converted'] = True
            else:
                if active_parent(stack):
                    out.append(line)
        elif kw == 'else':
            top = stack[-1]
            if top['known']:
                top['cur'] = not top['taken']
                top['taken'] = True
            else:
                if active_parent(stack):
                    out.append(line)
        elif kw == 'endif':
            top = stack.pop()
            if not top['known'] and all(x['cur'] for x in stack if x['known']):
                out.append(line)
    return out

def active_parent(stack):
    return all(x['cur'] for x in stack[:-1] if x['known'])

PC = {'PAL': 0, 'MATCHING': 0, 'PLATFORM_64BIT': 1, 'AVOID_UB': 1, 'PIRACYCHECKS': 0, '_LANGUAGE_C': 1}
PC_UNDEF = {'PLATFORM_N64', 'PD_DEVTEST'}

def resolve_for(lines, version):
    d = dict(PC); d['VERSION'] = VERS[version]
    return resolve(lines, d, PC_UNDEF)

def strip_noncode(text):
    # blanks out comments, strings and chars (same length) for brace matching,
    # and the #else/#elif parts of the #ifs left (only the first part counts)
    out = list(text); i = 0; n = len(text)
    depth = []
    pos = 0
    for line in text.split('\n'):
        s = line.strip()
        m = re.match(r'#\s*(if|ifdef|ifndef|elif|else|endif)\b', s)
        if m:
            kw = m.group(1)
            if kw in ('if', 'ifdef', 'ifndef'): depth.append(True)
            elif kw in ('elif', 'else') and depth: depth[-1] = False
            elif kw == 'endif' and depth: depth.pop()
        elif not all(depth):
            for k in range(pos, pos + len(line)): out[k] = ' '
        pos += len(line) + 1
    while i < n:
        c = text[i]
        if text.startswith('//', i):
            j = text.find('\n', i); j = n if j < 0 else j
            for k in range(i, j): out[k] = ' '
            i = j
        elif text.startswith('/*', i):
            j = text.find('*/', i + 2); j = n if j < 0 else j + 2
            for k in range(i, j):
                if out[k] != '\n': out[k] = ' '
            i = j
        elif c in '"\'':
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == '\\' else 1
            for k in range(i + 1, min(j, n)): out[k] = ' '
            i = j + 1
        else:
            i += 1
    return ''.join(out)

def toplevel(text):
    """[(kind, name, start, end)] of top-level items: functions with their bodies."""
    clean = strip_noncode(text)
    items = []
    depth = 0; last = 0; i = 0; n = len(clean)
    while i < n:
        c = clean[i]
        if c == '#' and (i == 0 or clean[i-1] == '\n') and depth == 0:
            j = clean.find('\n', i)
            while j > 0 and clean[j-1] == '\\': j = clean.find('\n', j + 1)
            j = n if j < 0 else j
            last = j; i = j; continue
        if c == '{':
            if depth == 0:
                header = clean[last:i]
                bstart = i
            depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0:
                h = header.strip()
                m = re.search(r'(\w+)\s*\(', h)
                isfunc = m and '=' not in h.split('(')[0] and not h.startswith(('struct', 'union', 'enum', 'typedef')) or (m and re.match(r'^(static\s+)?(inline\s+)?struct\s+\w+\s*\*', h))
                if isfunc and '=' not in h:
                    hs = last + (len(header) - len(header.lstrip()))
                    items.append((m.group(1), hs, i + 1))
                last = i + 1
        elif c == ';' and depth == 0:
            last = i + 1
        i += 1
    return items


root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
SRC = os.path.join(root, 'src', 'game', 'game_1531a0.c')
UNDEF = {'PLATFORM_N64', 'PD_DEVTEST', 'MODLANG'}

def resolve_file(path, version):
    d = dict(PC); d['VERSION'] = VERS[version]; d['TEXT_PALCODE'] = 1
    return '\n'.join(resolve(open(path, encoding='utf-8').read().split('\n'), d, UNDEF))

def norm(t):
    t = re.sub(r'//[^\n]*', '', t)
    t = re.sub(r'/\*.*?\*/', '', t, flags=re.S)
    return re.sub(r'\s+', ' ', t).strip()

def statements(text):
    """The top-level statements of text between functions (declarations, #lines)."""
    out = []
    clean = strip_noncode(text)
    depth = 0; start = 0; i = 0
    while i < len(text):
        c = clean[i]
        if c == '#' and depth == 0 and (i == 0 or clean[i - 1] == '\n'):
            j = text.find('\n', i)
            j = len(text) if j < 0 else j
            if text[start:i].strip():
                out.append(text[start:i])
            out.append(text[i:j])
            start = i = j
            continue
        if c in '{(': depth += 1
        elif c in '})': depth -= 1
        elif c == ';' and depth == 0:
            out.append(text[start:i + 1]); start = i + 1
        i += 1
    if text[start:].strip():
        out.append(text[start:])
    return out

def declname(stmt):
    """The variable a declaration defines, its declaration without the value, or None."""
    s = re.sub(r'/\*.*?\*/', '', re.sub(r'//[^\n]*', '', stmt), flags=re.S).strip() # (a comment alone: none)
    if not s or s.startswith('#') or s.startswith('extern') or s.startswith('typedef'):
        return None
    head = s.split('=', 1)[0].rstrip(';').strip()
    if '(' in head and not re.search(r'\(\s*\*\s*\w+\s*\)', head):
        return None # a prototype
    if re.match(r'^(struct|union|enum)\s+\w+\s*\{', s) and s.rstrip(';').rstrip().endswith('}'):
        return None # a type
    m = re.search(r'(\w+)\s*((\[[^\]]*\])*)\s*$', head)
    if not m:
        return None
    return m.group(1), head

def main():
    jpn = resolve_file(SRC, 'VERSION_JPN_FINAL')
    ntsc = resolve_file(SRC, 'VERSION_NTSC_FINAL')
    fj = {n: (s, e) for n, s, e in toplevel(jpn)}
    fn = {n: (s, e) for n, s, e in toplevel(ntsc)}

    jpnonly = [n for n in fj if n not in fn]
    differ = [n for n in fj if n in fn and norm(jpn[fj[n][0]:fj[n][1]]) != norm(ntsc[fn[n][0]:fn[n][1]])]
    renamed = set(jpnonly) | set(differ)

    ntscvars = set()
    pos = 0
    for n, s, e in sorted(toplevel(ntsc), key=lambda x: x[1]):
        for st in statements(ntsc[pos:s]):
            d = declname(st)
            if d: ntscvars.add(d[0])
        pos = e
    for st in statements(ntsc[pos:]):
        d = declname(st)
        if d: ntscvars.add(d[0])

    def rename(code):
        return re.sub(r'\b(%s)\b' % '|'.join(sorted(renamed, key=len, reverse=True)), lambda m: m.group(1) + 'Jpn', code)

    out = ['// Generated by tools/mkjpntext.py from src/game/game_1531a0.c (VERSION_JPN_FINAL). Do not edit.']
    items = sorted(toplevel(jpn), key=lambda x: x[1])
    pos = 0
    header_done = False
    body = []
    for n, s, e in items + [(None, len(jpn), len(jpn))]:
        for st in statements(jpn[pos:s]):
            t = st.strip()
            if not t:
                continue
            if t.startswith('#include'):
                if not header_done:
                    out.append(t)
                continue
            if t.startswith('#define TEXT_PALCODE') or 'the PAL version\'s text code' in t:
                continue
            if not header_done:
                header_done = True
                out += ['#include "modjpntext.h"', '#include "hdtext.h" // MOD: hd text', '', '#ifdef MODLANG', '', '#undef VERSION', '#define VERSION VERSION_JPN_FINAL', '']
                for jn in sorted(jpnonly):
                    code = jpn[fj[jn][0]:fj[jn][1]]
                    out.append(rename(code[:code.index('{')].strip()) + ';')
                out.append('')
            if t.startswith('#'):
                body.append(t); continue
            d = declname(st)
            if d is None:
                body.append(st.strip('\n'))
            elif d[0] in ntscvars:
                body.append('extern ' + re.sub(r'^static\s+', '', d[1]) + ';')
            else:
                body.append(st.strip()) # (only the JPN version has it: its own)
        if n is None:
            break
        if n in renamed:
            code = jpn[s:e]
            body.append('')
            body.append(rename(code))
        pos = e
    out += body
    out += ['', '#endif', '']

    with open(os.path.join(root, 'port', 'src', 'modjpntext.c'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(out))

    # Their prototypes (the ones game_1531a0.c hands over to)
    hdr = ['// Generated by tools/mkjpntext.py. Do not edit.', '#ifndef _IN_MODJPNTEXT_H', '#define _IN_MODJPNTEXT_H', '',
           '#ifdef MODLANG', '#include "types.h"', '']
    for n in sorted(differ):
        code = jpn[fj[n][0]:fj[n][1]]
        proto = code[:code.index('{')].strip()
        hdr.append(re.sub(r'\b%s\b' % n, n + 'Jpn', proto, count=1) + ';')
    hdr += ['', '#endif', '', '#endif', '']
    with open(os.path.join(root, 'port', 'include', 'modjpntext.h'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(hdr))

    sys.stderr.write('mkjpntext: %d functions (%d only the JPN version has): %s\n' % (len(renamed), len(jpnonly), ' '.join(sorted(differ))))

if __name__ == '__main__':
    main()
