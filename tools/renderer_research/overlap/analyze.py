"""Offline analysis of explicitly paired synthetic renderer submissions."""
import argparse
from collections import Counter
import json
import sys


def _fields(value, expected, where):
    if not isinstance(value, dict) or set(value) != set(expected):
        raise ValueError(f"{where}: expected exactly {', '.join(expected)}")


def _id(value, where):
    if type(value) is not int or value < 0:
        raise ValueError(f"{where}: expected a nonnegative integer")


def _name(value, where):
    if not isinstance(value, str) or not value.strip():
        raise ValueError(f"{where}: expected a nonempty string")


def _view(value, where):
    _fields(value, ('view_id', 'expected_submitted', 'records'), where)
    _id(value['view_id'], where + '.view_id')
    _id(value['expected_submitted'], where + '.expected_submitted')
    records = value['records']
    if not isinstance(records, list):
        raise ValueError(f"{where}.records: expected a list")
    if len(records) != value['expected_submitted']:
        raise ValueError(f"{where}: submitted count does not match expected_submitted")
    eligible = Counter()
    fallback = Counter()
    for index, record in enumerate(records):
        loc = f'{where}.records[{index}]'
        _fields(record, ('object_id', 'mesh_id', 'material_id', 'fallback_reason'), loc)
        for field in ('object_id', 'mesh_id', 'material_id'):
            _id(record[field], loc + '.' + field)
        reason = record['fallback_reason']
        if reason is None:
            eligible[(record['object_id'], record['mesh_id'], record['material_id'])] += 1
        else:
            _name(reason, loc + '.fallback_reason')
            fallback[reason] += 1
    return eligible, fallback


def analyze(data):
    """Validate input and return per-pair and summed synthetic overlap counts.

    Raises ValueError for invalid input; does not mutate data.
    """
    _fields(data, ('pairs',), 'input')
    if not isinstance(data['pairs'], list):
        raise ValueError('input.pairs: expected a list')
    pairs = []
    keys, used = set(), set()
    totals = Counter()
    total_fallback = {'main': Counter(), 'pip': Counter()}
    for index, pair in enumerate(data['pairs']):
        loc = f'pairs[{index}]'
        _fields(pair, ('frame_id', 'pair_id', 'pass_family', 'main', 'pip'), loc)
        _id(pair['frame_id'], loc + '.frame_id')
        _id(pair['pair_id'], loc + '.pair_id')
        _name(pair['pass_family'], loc + '.pass_family')
        key = (pair['frame_id'], pair['pair_id'])
        if key in keys:
            raise ValueError(f'{loc}: duplicate frame/pair key')
        keys.add(key)
        main, main_fallback = _view(pair['main'], loc + '.main')
        pip, pip_fallback = _view(pair['pip'], loc + '.pip')
        for view in (pair['main'], pair['pip']):
            usage = (pair['frame_id'], view['view_id'], pair['pass_family'])
            if usage in used:
                raise ValueError(f'{loc}: view/pass reused in frame')
            used.add(usage)
        matched = sum((main & pip).values())
        counts = {
            'unique_object_intersection': len({x[0] for x in main} & {x[0] for x in pip}),
            'exact_multiset_matches': matched,
            'main_eligible_unmatched': sum(main.values()) - matched,
            'pip_eligible_unmatched': sum(pip.values()) - matched,
        }
        totals.update(counts)
        total_fallback['main'].update(main_fallback)
        total_fallback['pip'].update(pip_fallback)
        pairs.append({'frame_id': key[0], 'pair_id': key[1], 'pass_family': pair['pass_family'],
                      **counts, 'fallback_counts': {'main': dict(sorted(main_fallback.items())),
                                                    'pip': dict(sorted(pip_fallback.items()))}})
    return {'pairs': pairs, 'totals': {**{k: totals[k] for k in (
        'unique_object_intersection', 'exact_multiset_matches', 'main_eligible_unmatched',
        'pip_eligible_unmatched')}, 'fallback_counts': {
            side: dict(sorted(counts.items())) for side, counts in total_fallback.items()}}}


def _unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f'duplicate JSON key: {key}')
        result[key] = value
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('input', help='synthetic JSON input file')
    args = parser.parse_args(argv)
    try:
        with open(args.input, encoding='utf-8') as stream:
            data = json.load(stream, object_pairs_hook=_unique_object)
        result = analyze(data)
    except (OSError, UnicodeError, ValueError) as error:
        print(f'error: {error}', file=sys.stderr)
        return 1
    json.dump(result, sys.stdout, indent=2, sort_keys=True)
    print()
    return 0


if __name__ == '__main__':
    sys.exit(main())
