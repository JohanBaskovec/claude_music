#!/usr/bin/env python3
"""
ly2notes.py — extrait un mouvement d'un fichier LilyPond en hauteurs absolues
(comme bwv1013.ly du projet Mutopia) et le sort en JSON : liste de notes
{midi, dur (en noires), bar}, dans l'ordre joué (reprises développées).

Ne gère que ce qu'il faut pour ce type de partition : notes absolues (c'' = do5),
durées, points, silences, \\repeat volta 2 { } \\alternative { {..} {..} }.

Usage : ly2notes.py <fichier.ly> <nom du bloc> <sortie.json>
"""
import json, re, sys

SEMI = {'c': 0, 'd': 2, 'e': 4, 'f': 5, 'g': 7, 'a': 9, 'b': 11}


def block(text, name):
    i = text.index(name + ' =')
    i = text.index('{', i)
    depth, j = 0, i
    while True:
        if text[j] == '{':
            depth += 1
        elif text[j] == '}':
            depth -= 1
            if depth == 0:
                return text[i + 1:j]
        j += 1


def tokens(s):
    s = re.sub(r'%.*', '', s)
    return re.findall(r'\\repeat\s+volta\s+\d+|\\alternative|\\[a-zA-Z]+|[{}|]|[a-gr](?:is|es|s)*[\',]*[?!]?\d*\.*(?:\\fermata)?|"[^"]*"|\S+', s)


def parse_seq(toks, i, out, state):
    """Lit jusqu'au '}' correspondant ; ajoute les notes à out. Renvoie l'indice."""
    while i < len(toks):
        t = toks[i]
        if t == '}':
            return i + 1
        if t == '{':
            i = parse_seq(toks, i + 1, out, state)
            continue
        if t.startswith('\\repeat'):
            body = []
            assert toks[i + 1] == '{'
            i = parse_seq(toks, i + 2, body, state)
            alts = []
            if i < len(toks) and toks[i] == '\\alternative':
                assert toks[i + 1] == '{'
                i += 2
                while toks[i] == '{':
                    a = []
                    i = parse_seq(toks, i + 1, a, state)
                    alts.append(a)
                assert toks[i] == '}'
                i += 1
            if alts:
                out += body + alts[0] + body + alts[1]
            else:
                out += body + body
            continue
        if t in ('\\clef', '\\key', '\\time', '\\bar'):
            i += 3 if t == '\\key' else 2
            continue
        if t.startswith('\\') or t == '|' or t.startswith('"'):
            i += 1
            continue
        m = re.fullmatch(r'([a-gr])((?:is|es|s)*)([\',]*)[?!]?(\d*)(\.*)(\\fermata)?', t)
        if not m:
            i += 1
            continue
        letter, acc, octs, dur, dots, ferm = m.groups()
        if dur:
            state['dur'] = 4.0 / int(dur)
            state['dots'] = len(dots)
        d = state['dur'] * (2 - 0.5 ** state['dots']) if dur else state['dur'] * (2 - 0.5 ** state['dots'])
        if letter == 'r':
            out.append({'midi': None, 'dur': d})
        else:
            a = acc.count('is') - acc.count('es') - (1 if acc == 's' else 0)
            octave = 3 + octs.count("'") - octs.count(',')
            out.append({'midi': 12 * (octave + 1) + SEMI[letter] + a, 'dur': d, 'fermata': bool(ferm)})
        i += 1
    return i


def main():
    text = open(sys.argv[1]).read()
    b = block(text, sys.argv[2])
    toks = tokens(b)
    notes = []
    state = {'dur': 1.0, 'dots': 0}
    parse_seq(toks + ['}'], 0, notes, state)
    json.dump(notes, open(sys.argv[3], 'w'))
    total = sum(n['dur'] for n in notes)
    print(f'{len(notes)} notes, {total:.2f} noires ({total / 4:.2f} mesures de 4/4)', file=sys.stderr)


if __name__ == '__main__':
    main()
