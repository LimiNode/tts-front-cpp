#!/usr/bin/env python3
"""Compare mixed_numeric_probe binaries built against two revisions."""
import hashlib
import random
import subprocess
import sys

import generate_typed_ownership_probes as probes


def inputs():
    for generate in (probes.mixed_field_inputs, probes.numeric_path_inputs,
                     probes.boundary_inputs, probes.structural_inputs, probes.stress_inputs,
                     probes.ownership_inputs, probes.extra_inputs):
        yield from generate()
    rng = random.Random(110111)
    pieces = ('x', ' ', '\t', '\r', '\n', '\u00a0', '\u202f', '(', ')', '5kg', '3м', '5.2',
              '2,0', '4mm', '1.2.3', '-', '+', '−', '1234', '1', '0', '0.9', '$', '$2',
              '$-4', '-0.01', '$1.2', '$4.5_a', '_', 'а', 'Ё', 'ж́', 'кг', 'м', 'мм',
              'руб', 'руб.', 'руб...', 'килограмм', 'кѓ', 'м́', 'kg', 'm', 'GB', 'MB',
              'cm', 'kgplus', 'mm', 'meters', 'miles', 'kilometer', 'kilograms',
              'millimetres', '9,9', '9.9', '́', 'é', '🍁', '%', '€', '/', '!', '.', ',',
              ':', '...', ';')
    for _ in range(50000):
        yield ''.join(rng.choices(pieces, k=rng.randint(1, 21)))


def main(reference, current):
    cases = list(inputs())
    payload = b''.join(case.encode().hex().encode() + b'\n' for case in cases)

    def run(path):
        result = subprocess.run([path], input=payload, stdout=subprocess.PIPE, check=True)
        rows = result.stdout.splitlines()
        if len(rows) != len(cases):
            raise SystemExit(f'{path}: expected {len(cases)} rows, got {len(rows)}')
        digest = hashlib.sha256(b'\n'.join(rows) + b'\n').hexdigest()
        print(path, len(rows), digest)
        return rows

    for case, before, after in zip(cases, run(reference), run(current)):
        if before != after:
            raise SystemExit(f'{case!r}: {before!r} != {after!r}')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        raise SystemExit('usage: compare_mixed_numeric.py REFERENCE_PROBE CURRENT_PROBE')
    main(*sys.argv[1:])
