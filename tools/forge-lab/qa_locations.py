"""Explicit canonical roots for future local QA; unset defaults stay unchanged.

No directories/configuration are created. These values configure future callers;
they never rewrite historical manifests or relax preference-target link guards.
"""
from __future__ import annotations

import os
from pathlib import Path
import stat
from typing import Mapping

VARIABLES = {
    'repo': 'CLONEDIVERS_QA_REPO_ROOT',
    'harness': 'CLONEDIVERS_QA_HARNESS_ROOT',
    'area': 'CLONEDIVERS_QA_AREA',
    'forge': 'HD2H_HELLFORGE_ROOT',
}
DEFAULTS = {
    'repo': Path('D:/ClaudeWork/clonedivers-dev'),
    'harness': Path('D:/ClaudeWork/clonedivers-lab/holistic-harness'),
    'area': Path('D:/ClaudeWork/qa/v230-holistic'),
    'forge': Path('D:/HellForge'),
}


def canonical_directory(value: str) -> Path:
    if not value or value != value.strip():
        raise ValueError('Explicit QA root must be a nonempty canonical path')
    # Refuse UNC/device syntax before any network or special-device resolution.
    if value.replace('/', '\\').startswith('\\\\'):
        raise ValueError('Explicit QA root must be a local directory')
    path = Path(value)
    if not path.is_absolute() or path.parent == path or '..' in path.parts:
        raise ValueError('Explicit QA root must be an absolute non-root directory')
    for item in [*reversed(path.parents), path]:
        info = item.lstat()
        if stat.S_ISLNK(info.st_mode) or getattr(info, 'st_file_attributes', 0) & 0x400:
            raise ValueError('Explicit QA root or ancestor is a link/reparse point: ' + str(item))
    if not path.is_dir():
        raise ValueError('Explicit QA root must be an existing directory')
    resolved = path.resolve(strict=True)
    if os.path.normcase(str(path)) != os.path.normcase(str(resolved)):
        raise ValueError('Explicit QA root must name its canonical location')
    return resolved


def load_locations(environ: Mapping[str, str] | None = None, *, repo_default: Path | None = None) -> dict[str, Path]:
    env = os.environ if environ is None else environ
    result = dict(DEFAULTS)
    if repo_default is not None:
        result['repo'] = Path(repo_default)
    explicit = []
    for key, variable in VARIABLES.items():
        if variable in env:
            result[key] = canonical_directory(env[variable])
            explicit.append(key)
    # Canonical overrides cannot put source, logs/evidence and installation in
    # overlapping trees. Unset legacy defaults preserve their prior semantics.
    if explicit:
        resolved = {key: path.resolve(strict=False) for key, path in result.items()}
        for first in explicit:
            for second in result:
                if first != second and (resolved[first].is_relative_to(resolved[second]) or
                                        resolved[second].is_relative_to(resolved[first])):
                    raise ValueError('QA root trees overlap: ' + first + '/' + second)
    return result
