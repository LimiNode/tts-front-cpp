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


def local_ownership_neighbors():
    yield from ('Тариф 1234,2; 4', 'Тариф 1234,2; 4 kg', 'после 1-2 kg',
                '1%January 2, 2024', 'Курс 2024. Вес 2 kg. И всё.',
                'January 2, 2024 100 km/h', 'Видеокарта RTX 4090 256 mm',
                'Тест CUDA 12 100 mm', '1234,2 000 кѓ',
                '1e- 2 до', 'во 1500 книгу / +01см,', '2 книги#4 и +2 книги',
                '2 002 задачи#4', 'после 2GB', 'Размер 3×4; 2 кг.',
                'после 2 000 руб.; 4', 'Цена 2 000 –\u00a03 000 ₽; 4',
                'Курс 2024. Вес 2 kg.\nПлан 3050. Вес 1 kg.',
                'Цена:-2\u202f000; 4', 'OpenAI:−2 задачи', 'Срок 2024. 2 kg.',
                '2,5 руб. https://example.com/1234,2/000', '24×7. 24×7.')
    gaps = (' ', '\t', '\u00a0', '\u202f', ' \u00a0', '\u202f ', ' \u202f', '\u00a0\t')
    tails = ('', ' кг', ' кѓ', ' кѓ слово', ' кгx', ' кгя', ' kg',
             ' kǵ', ' kǵ word', ' kgx', ' kgя', ' kg.', ' kg/4',
             ' kg /4', ' руб.', ' ₽', ' ₽/4', ' ₽ / 4', '; 4', '. 4',
             '\n4', ' мм; 4', ' кѓ; 4', ' mm; 4 kg', ' — 3{gap}000 ₽; 4')
    for sign, gap in product(('', '+', '-', '−'), gaps):
        numbers = ('2', f'2{gap}000', f'1234,2{gap}000', f'1234{gap}567')
        for core, tail in product(numbers, tails):
            for prefix in ('Цена: ', 'после '):
                yield prefix + sign + core + tail.format(gap=gap)
        for label in ('Цена:', 'Тариф №2,', 'January 2, 2024,', 'Видеокарта RTX 4090 ', 'Price:'):
            yield f'{label}{sign}2{gap}000; 4'
            yield f'{label}{sign}1234,2{gap}000/−4 001 руб.'
        for dash in ('-', '–', '—', '−'):
            yield f'Цена {sign}2 000 {dash}{gap}3 000 ₽; 4'
        for cur in ('$', '₽', '€'):
            for pref in sorted({sign + cur, cur + sign}):
                yield f'Цена {pref}1234,2{gap}000 кѓ; 4'
                yield f'Price {pref}1,234.502; 4'
    for field, gap, tail in product(
            ('2024.', '2024,', '2024:', '2024,2 000;', '11.12.2024;', '12:30;',
             'HTTP/2.', '2024. Курс 2024.'),
            (' ', '\n', '   ', '\t'),
            ('', ' И всё.', ' Abc.', '\nПотом 4.', ' Затем ещё одно независимое предложение.')):
        yield f'Курс {field}{gap}Вес 2 kg.{tail}'


def adjacent_field_inputs():
    signs = ('', '+', '-', '−')
    gaps = (' ', '\t', '\n', '\u00a0', '\u202f')
    for sign, amount, gap, field in product(
            signs, ('99,99', '123,56', '1234,56', '345,1234', '1234,2 000'), gaps,
            ('12:30', '22.05.2024', '20%', '100%', '100 %', '2,5 кг', '100,5 кг',
             '100 кг', '100 kg', '100/4', '12 345 кг', '100 000 кг', '100 000%', '100 000,5 кг',
             '000 192.168.1.1', '192.168.1.1', 'v1.2', 'https://example.org/2',
             'a2@example.org', '000', '000 кѓ', '000 кѓ слово', '000 кгx', '000 кгя',
             '000 кг.', '000 кг/4', '000 кг / 4', '000; 4')):
        yield f'Сумма {sign}{amount}{gap}{field}'
    for gap, sign, right in product(('', *gaps), signs, ('2', '100%', '2,5 кг', '3 000 ₽')):
        yield f'Курс 1234,56{gap}{sign}{right}'
    for governor, sign, gap, tail in product(
            ('после', 'из'), signs, gaps,
            ('', ' 192.168.1.1; 4', ' 22.05.2024', ' 12:30', ' руб.', ' ₽', ' кѓ',
             ' кѓ слово', ' кгx', ' кгя', ' кг.', ':5 ₽', ',15.50 $; 4', '/4', ' /4', '; 4')):
        yield f'{governor} {sign}1{gap}200{tail}'
    for left, right in product(('после 12345', 'из 21', 'после 2 000 руб.', '32.11.2024'),
                               ('после 1 200 192.168.1.1', 'из 2 000:5 ₽')):
        yield f'{left}; {right}; 4'
        yield f'{right}; {left}; 4'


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
                                    ('mixed-fields', mixed_field_inputs(), 6144),
                                    ('neighbors', list(dict.fromkeys(local_ownership_neighbors())),
                                     5873),
                                    ('adjacent-fields', list(adjacent_field_inputs()), 3552)):
        assert len(inputs) == len(set(inputs)) == expected
        data = b''.join(text.encode().hex().encode() + b'\n' for text in inputs)
        path = dest / (label + '.hex')
        path.write_bytes(data)
        print(path.name, len(inputs), 'inputs,', len(inputs) * 8, 'calls,', hashlib.sha256(data).hexdigest())
