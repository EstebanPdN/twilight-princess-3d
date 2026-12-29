#!/usr/bin/env python3
"""Keep format 3 save directories stable across generator upgrades."""
from hashlib import sha256

from rando import seed


def save_id(run):
    return sha256(seed.pack(run, 'Amber Test Run')).hexdigest()[:16]


if __name__ == '__main__':
    # Synthetic seed and its save directory from the v1.0.5 packer. A changed
    # boss exit or a deleted actor must distinguish runs with the same name.
    run = dict(formatVersion='3', mStartHour=6, mMapBits=1, mSettings={i: 0 for i in range(18)},
               mStartEventFlags=[1234], mTreasureChestOverrides={12: 99},
               mItemLocations={'Chest': dict(itemId=99, stage=7, flag=12)},
               mObjectPatches={14: {42: {'data': '00'}}}, mTextOverrides={},
               mEntranceOverrides={2: 3}, mReturnToPlaceOverrides={7: 3})
    previous = save_id(run)
    assert previous == '6b9a16df5a332d3a'
    assert save_id(dict(run, mEntranceOverrides={2: 4})) != previous
    assert save_id(dict(run, mObjectPatches={})) != previous
