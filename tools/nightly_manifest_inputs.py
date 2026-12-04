"""Resolve the actual Windows/Linux embedded manifests for nightly link checks."""

from pathlib import Path
import xml.etree.ElementTree as ET


RESOURCE_NAMES = (
    "Clonedivers.Forge.Gameplay.json",
    "Clonedivers.HellForge.Manifest.json",
    "Clonedivers.HellForge.Empire.Manifest.json",
)


def embedded_manifests(root: Path) -> tuple[str, list[str]]:
    """Require one concrete existing manifest per role, shared by both launchers."""
    root = root.resolve()
    selected: list[dict[str, str]] = []
    for project_name in ("Clonedivers", "Clonedivers.Linux"):
        project = root / project_name / f"{project_name}.csproj"
        resources: dict[str, str] = {}
        for entry in ET.parse(project).getroot().iter("EmbeddedResource"):
            logical_name = entry.get("LogicalName")
            if logical_name not in RESOURCE_NAMES:
                continue
            if logical_name in resources:
                raise ValueError(f"{project}: duplicate resource {logical_name}")
            include = entry.get("Include", "").replace("\\", "/")
            if not include or any(marker in include for marker in ("$(", "@(", "*", "?", ";")):
                raise ValueError(f"{project}: resource requires a concrete Include: {logical_name}")
            path = (project.parent / include).resolve()
            if not path.is_relative_to(root) or not path.is_file():
                raise ValueError(f"{project}: missing or outside-repository resource: {include}")
            resources[logical_name] = path.relative_to(root).as_posix()
        if set(resources) != set(RESOURCE_NAMES):
            raise ValueError(f"{project}: missing required embedded manifest(s): {set(RESOURCE_NAMES) - set(resources)}")
        selected.append(resources)
    if selected[0] != selected[1]:
        raise ValueError("Windows and Linux embedded manifests disagree")
    resources = selected[0]
    return resources[RESOURCE_NAMES[0]], [resources[name] for name in RESOURCE_NAMES[1:]]
