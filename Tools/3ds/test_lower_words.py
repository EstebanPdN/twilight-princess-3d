#!/usr/bin/env python3
"""The lower screen says every word of the port in the player's language, and nothing of the game prints on it.

The game's own `printf` goes to the text console of the lower screen: "save cmdState 1"
stood over the map after every save until v1.0. OSReport goes to the log.
"""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / 'Source'
RUNTIME = SOURCE / 'platforms/3ds/runtime'
# Buttons, slots, signs and the names of the port and of characters are the same everywhere.
SAME = {'I', 'II', '>', '...', '???', ' ', '', 'Ooccoo', 'Ooccoo Jr.', '-'}
SPOKEN = r'(?:drawText|drawFit|textFit|textWidth|cornerLabel|placeholder|setMessage|companionMessage|say)\(([^;]*?)\);'
# These print only in builds or on machines that are not the console's.
ELSEWHERE = {'m_Do/m_Do_MemCard.cpp': 'NAND of the Wii', 'm_Do/m_Do_main.cpp': 'command line of the desktop',
             'm_Do/m_Do_machine.cpp': 'exception callback of the GameCube', 'm_Do/m_Do_printf.cpp': 'not in the 3DS build',
             'd/d_event_data.cpp': 'DEBUG only'}


def words():
    text = (RUNTIME / 'companion_words.hpp').read_text(encoding='utf-8')
    rows = re.findall(r'^    \{\{(.+)\}\},$', text, re.M)
    table = [[eval('b' + re.sub(r'" "', '" b"', word)) for word in re.findall(r'"(?:[^"\\]|\\.)*"(?: "(?:[^"\\]|\\.)*")*', row)] for row in rows]
    for row in table:
        assert len(row) == 5 and all(row), row
        assert len({word.count(b'%s') for word in row}) == 1, row
        assert all(re.findall(b'\x02.', word) == re.findall(b'\x02.', row[0]) for word in row), row
        for word in row:
            word.decode('cp1252')
    english = [row[0].decode() for row in table]
    assert len(set(english)) == len(english), 'a word is there twice'
    return set(english)


def main():
    known, seen, missing = words(), set(), set()
    for path in sorted(RUNTIME.glob('companion*.cpp')):
        text = path.read_text(encoding='utf-8')
        spoken = [literal for call in re.findall(SPOKEN, text, re.S) for literal in re.findall(r'"((?:[^"\\]|\\.)*)"', call)]
        spoken += re.findall(r'return "([^"]+)";', '\n'.join(re.findall(r'char\* (?:contextLabel|collectContextLabel)\(.*?\n}', text, re.S)))
        spoken += [name for names in re.findall(r'TAB_NAME\[3\] = \{(.*?)\}', text) for name in re.findall(r'"(.*?)"', names)]
        for word in spoken:
            word = re.sub(r'\\x([0-9a-fA-F]{2})', lambda m: chr(int(m[1], 16)), word)
            if word in SAME or (word not in known and not re.search('[A-Za-z]{2}', re.sub(r'%\S', '', word))):
                continue
            (seen if word in known else missing).add(word)
    assert not missing, f'no translation in companion_words.hpp: {sorted(missing)}'
    assert len(seen) > 20, sorted(seen)
    for path in sorted((SOURCE / 'src').rglob('*')):
        name = path.relative_to(SOURCE / 'src').as_posix()
        if path.suffix not in ('.cpp', '.c', '.inc') or name.startswith('dusk/') or name in ELSEWHERE:
            continue
        for number, line in enumerate(path.read_text(encoding='utf-8', errors='replace').splitlines(), 1):
            assert not re.match(r'\s*(?:std::)?(?:printf|puts|putchar|vprintf)\s*\(', line), f'{name}:{number} prints on the lower screen: use OSReport'
    print(f'lower screen: {len(known)} words in 5 languages, {len(seen)} found where they are drawn; the game prints nothing on it')


if __name__ == '__main__':
    main()
