"""Build the source release from the committed contents of the checkout."""

import argparse
import hashlib
import posixpath
import re
import subprocess
import tempfile
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
PREFIX = "PlanetLab-source/"
NS = {"ms": "http://schemas.microsoft.com/developer/msbuild/2003"}


def check_solution(archive):
    def read(path):
        return archive.read(PREFIX + path)

    for path in (".vsconfig", "CMakePresets.json", "README.md", "vs/PlanetLab.Common.props"):
        archive.getinfo(PREFIX + path)
    solution = read("PlanetLab.sln").decode("utf-8-sig")
    projects = re.findall(r'^Project\("[^"]+"\) = "[^"]+", "([^"]+\.vcxproj)"', solution, re.M)
    projects = {path.replace("\\", "/") for path in projects}
    required = {f"vs/{name}.vcxproj" for name in ("PlanetLab", "planet_core", "planet_cli", "planet_tests")}
    if required - projects:
        raise ValueError(f"Missing solution projects: {sorted(required - projects)}")
    compiled = set()
    for project in sorted(projects):
        root = ET.fromstring(read(project))
        for item in ("ClCompile", "ClInclude", "ProjectReference", "Import"):
            attr = "Project" if item == "Import" else "Include"
            for node in root.findall(f".//ms:{item}[@{attr}]", NS):
                ref = node.attrib[attr].replace("\\", "/")
                if item == "Import" and ref.startswith("$(VCTargetsPath)/"):
                    continue
                path = posixpath.normpath(posixpath.join(posixpath.dirname(project), ref))
                archive.getinfo(PREFIX + path)
                if item == "ClCompile":
                    compiled.add(path)
    sources = {
        path[len(PREFIX):] for path in archive.namelist()
        if path.startswith((PREFIX + "src/", PREFIX + "tests/")) and path.endswith(".cpp")
    }
    if sources - compiled:
        raise ValueError(f"Sources missing from Visual Studio projects: {sorted(sources - compiled)}")


def package(output):
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as temp:
        staging = Path(temp)
        zip_path = staging / "source.zip"
        subprocess.run(
            ["git", "archive", "--format=zip", "-9", f"--prefix={PREFIX}", f"--output={zip_path}",
             "HEAD", "--", ".", ":(exclude)releases", ":(exclude).github"],
            cwd=ROOT, check=True,
        )
        with zipfile.ZipFile(zip_path) as archive:
            bad = archive.testzip()
            if bad:
                raise ValueError(f"Corrupt ZIP entry: {bad}")
            check_solution(archive)
            cmake = archive.read(PREFIX + "CMakeLists.txt").decode("utf-8")
            version = re.search(r"(?i)\bproject\(\s*PlanetLab\s+VERSION\s+(\d+\.\d+\.\d+)\b", cmake)
            if not version:
                raise ValueError("Cannot read PlanetLab version from CMakeLists.txt")
        name = f"PlanetLab-{version[1]}-source.zip"
        checksum = hashlib.sha256(zip_path.read_bytes()).hexdigest()
        entry = f"{checksum}  {name}"
        manifest = output / "SHA256SUMS.txt"
        lines = manifest.read_text(encoding="utf-8").splitlines() if manifest.exists() else []
        by_name = {line.partition("  ")[2]: index for index, line in enumerate(lines)}
        if name in by_name:
            lines[by_name[name]] = entry
        else:
            lines.append(entry)
        new_manifest = staging / manifest.name
        new_manifest.write_bytes(("\n".join(lines) + "\n").encode("utf-8"))
        zip_path.replace(output / name)
        new_manifest.replace(manifest)
    print(entry)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-dir", type=Path, default=ROOT / "releases")
    package(parser.parse_args().output_dir.resolve())
