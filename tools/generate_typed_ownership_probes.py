#!/usr/bin/env python3
"""Reproduce the supplementary input sets used in #110 review.

Creates ordered hexadecimal UTF-8 input streams for the public-result probe.
Every row is one input; run the independent public probe in all four modes
with both cleanup options. See docs/research/typed-candidate-ownership.md.
The stress property check in that report considered only cleanup=0.
"""
import hashlib
import random
from itertools import product
from pathlib import Path
import sys


def extra_inputs():
    return [''.join(parts) for parts in product(
        ('', '+', '-', '−'),
        ('1', '2 001', '2,5', '2 001,25'),
        ('руб', ' руб.', ' ₽', ' кг', ' GB'),
        ('', '́', '́ слово', '́a', '́ж', 'x', 'а', '.', ' #4', '/4', ' /4', ' / 4',
         ' 4', '; 4', ' +2 руб./4', '+2 руб./4', '+2 ₽/4'))]


def stress_inputs():
    prefixes = ('', 'Report ', 'Тест OpenAI ', 'В ', 'Тариф ', 'OpenAI:', 'RTX-4090 — ', '№',
                '1. ', 'id2:', 'Report: ', 'V2.1.0 — ', '1/', 'https://example.org/a/',
                'user@host.com ', 'http://x/1?cost=', 'Тариф 4 + ', '1$#x:', 'OpenAI:#',
                'V1.2 ', 'Тест 5 кг/')
    signs = ('', '+', '-', '−')
    tokens = ('2 000 ₽', '2 001 руб./4', '2 001 кг/4', '2,50 руб./2', '1 250,50 руб.', '2 000 ₽ #4',
              '2 000 ₽́', '2 kg/4 ₽', '2 000 GB/4', '2e+3 руб.', '1$#x:-1', '1e+x2 ₽', '02.01.2020/2',
              '1 001,1,234 руб.', '2 кѓ', '$2.50/2', '1кг/2 ₽')
    tails = ('', '; 4', '/4', ' #4', ' 3 кг/сутки', '́ слово', '́a', '́ж', ' и +2 руб./4',
             ' — 3 кг/сутки', '+2 ₽/4', ' # 4', ' 4', ' 4 001 ₽', ' м', ' / 4', ' — 4', '—4',
             ', 2 ГБ/день', ' /́x; 3', '/3 ₽', '/1 220 ₽', ' 1 200 ₽', ' — 1 250,50 руб.', 'kg',
             'a', '/5 ₽#6', ' /3. 4')
    rng = random.Random(741)
    return list(dict.fromkeys(''.join(rng.choice(values) for values in (prefixes, signs, tokens, tails))
                              for _ in range(12500)))


def ownership_inputs():
    heads = ("Тариф", "Цена", "Test", "RTX 4090", "RTX 12", "CUDA 12", "RTX 1",
             "OpenAI:-1 000", "OpenAI:−1 000", "OpenAI:+1 000", "OpenAI:-1 000 ₽",
             "RTX-4090", "http://host/12", "https://x/1", "3,14", "v2.00", "C++",
             "January 2, 2024", "in 2024", "12:45", "Сумма 4 000")
    gaps = (" ", ",", ".", ":", ", ", ". ", ": ", "–", "-", " — ", " - ", "; ", ",.", "..")
    tails = ("4 000 ₽", "+4 000 ₽", "-4 000 ₽", "−4 000 ₽",
             "2 000 kg/4", "2 000 mm", "256 mm", "1 000 000 ₽")
    return list(dict.fromkeys(''.join(parts) for parts in product(heads, gaps, tails)))


def calendar_field_inputs():
    forms = ('В{w}{y}{w}году', 'за{w}{y}{w}год.', 'в{w}{y}года', 'За{w}{y}год',
             'С{w}{y}{w}по{w}2024{w}год', 'с{w}2023{w}по{w}{y}{w}год',
             '{y}{w}г.', 'January{w}2,{w}{y}', 'February{w}29,{w}{y}',
             'in{w}{y}', 'FrOm{w}{y}{w}TO{w}2024', 'from{w}2020{w}to{w}{y}')
    return [p + form.format(w=w, y=y) + s
            for (p, s), w, y, form in product(
                (('', ''), ('x', '9'), ('Тест English ', ' 100 mm'), ('́', '/4; 5')),
                ('', ' ', '  ', '\t', '\r\n', '\v\f', '\u00a0', '\u202f'),
                ('2024', '2023', '0999', '2100', '+2024', '-2024', '−2024', '12345'),
                forms)]


def boundary_inputs():
    return [''.join(parts) for parts in product(
        ('', 'после ', 'до ', 'Report: план ', 'RTX 4090 ', '1. ', 'x', 'ж́'),
        ('', '+', '-', '−'),
        ('2', '2 000', '2\u00a0000', '2\u202f000', '2,000', '2.5'),
        ('', ' руб.', ' кг', ' kg', ' ₽'),
        ('', '́', '́ слово', 'x', 'я', '.', '/4', ' /4', ' #4', '; 3', ' — текст', ' next'))]


def structural_inputs():
    return [''.join(parts) for parts in product(
        ('', 'Report: план ', 'https://x/1 ', 'user@host.com ', 'id=', '(', '$', '− $ '),
        ('', '+', '-', '−'),
        ('7 (123) 456-78-90', '12 34', '12 / 34', '2%', '1.2%', '01.02.2020', '12:30',
         '1e+2x', '1e+x', '2,5 кг', '1234567890 ₽', '2 руб...foo'),
        ('', ')', ' /4', '́а', '́ word', '; 3', '\n4', '… 4'))]


def numeric_path_inputs():
    return [''.join(parts) for parts in product(
        ('', 'после ', 'из ', 'до ', 'Режим Test ', 'x-', '0.', 'Цена: ', 'Уже́ English '),
        ('', '+', '-', '−'),
        ('1', '2.23', '3,10', '12,3456', '012', '1234,2 000', '1e+2x'),
        ('', '%', ' %', '%2', ' %; 3', 'kg', ' mm', ' руб.', ' кѓ', ' kmABC', ' MB'))]


def mixed_field_inputs():
    return [''.join(parts) for parts in product(
        ('', 'Report: план ', 'Тест English (', 'x-', '4.', '4,', '2 ', 'Aж:'),
        ('', '-', '+', '−', '$', '-$', '$-', '++'),
        ('1', '00', '2.34', '3,45', '2,345.12', '1234,567', '2.3.4', '2,001,234'),
        ('', 'st', 'nd; 3rd', ' kg', '\tmm', 'mα', ' MB', 'kgXYя', 'кѓ', ' руб.',
         ' руб...x', '_id'))]


if __name__ == '__main__':
    dest = Path(sys.argv[1])
    dest.mkdir(parents=True, exist_ok=True)
    for label, inputs, expected in (('extra', extra_inputs(), 1360),
                                    ('stress', stress_inputs(), 10768),
                                    ('calendar-fields', calendar_field_inputs(), 3072),
                                    ('owners-2352', ownership_inputs(), 2352),
                                    ('boundaries', boundary_inputs(), 11520),
                                    ('structure', structural_inputs(), 3072),
                                    ('numeric-paths', numeric_path_inputs(), 2772),
                                    ('mixed-fields', mixed_field_inputs(), 6144)):
        assert len(inputs) == len(set(inputs)) == expected
        data = b''.join(text.encode().hex().encode() + b'\n' for text in inputs)
        path = dest / (label + '.hex')
        path.write_bytes(data)
        print(path.name, len(inputs), 'inputs,', len(inputs) * 8, 'calls,', hashlib.sha256(data).hexdigest())
