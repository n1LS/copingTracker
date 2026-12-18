"""Preset categories: the grouping of presets (e.g. "Piano", "Drum Sets")
read from a JSON file that sits next to the SF2 file.

Format::

    { "categories": [ { "name": "Piano", "bank": 0, "programs": [[0, 7]] }, ... ] }

``programs`` are inclusive ``[first, last]`` SF2 program ranges within
``bank``. The order of the categories (and, within one, ascending program
order) is the order of the presets in the generated header.
"""

from __future__ import annotations

import json
from dataclasses import dataclass
from pathlib import Path
from typing import List, Tuple


class CategoryError(Exception):
    """The categories are unusable or do not fit the SF2 content; fatal."""


@dataclass
class CategoryDef:
    name: str
    bank: int
    programs: List[Tuple[int, int]]


def default_categories() -> List[CategoryDef]:
    """Used when there is no categories file: everything, melodic first."""
    return [CategoryDef("Melodic", 0, [(0, 127)]), CategoryDef("Drum Sets", 128, [(0, 127)])]


def load_categories(path: Path) -> List[CategoryDef]:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        raise CategoryError(f"cannot read categories '{path}': {error}")
    result: List[CategoryDef] = []
    try:
        for item in data["categories"]:
            ranges = [(int(first), int(last)) for first, last in item["programs"]]
            if any(first < 0 or last < first for first, last in ranges):
                raise ValueError(f"bad program range in '{item['name']}'")
            result.append(CategoryDef(str(item["name"]), int(item["bank"]), ranges))
    except (KeyError, TypeError, ValueError) as error:
        raise CategoryError(f"malformed categories '{path}': {error!r}")
    if not result:
        raise CategoryError(f"categories '{path}' define no category")
    return result
