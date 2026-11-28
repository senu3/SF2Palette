# SPDX-License-Identifier: AGPL-3.0-only
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
from zipfile import ZIP_DEFLATED, ZipFile


ROOT = Path(__file__).resolve().parents[1]
PACKAGING = ROOT / "packaging"
SOURCES = json.loads((PACKAGING / "release-sources.json").read_text(encoding="utf-8"))
LICENSE_FILES = {
    "FluidSynth": (("LICENSE", "FluidSynth-LGPL-2.1.txt"), ("AUTHORS", "FluidSynth-AUTHORS.txt")),
    "GCEM": (("LICENSE", "GCEM-Apache-2.0.txt"), ("NOTICE.txt", "GCEM-NOTICE.txt")),
    "Ogg": (("COPYING", "Ogg-COPYING.txt"),),
    "Vorbis": (("COPYING", "Vorbis-COPYING.txt"),),
    "FLAC": (("COPYING.Xiph", "FLAC-COPYING.Xiph.txt"),),
    "Opus": (("COPYING", "Opus-COPYING.txt"), ("LICENSE_PLEASE_READ.txt", "Opus-LICENSE_PLEASE_READ.txt")),
    "libsndfile": (("COPYING", "libsndfile-LGPL-2.1.txt"), ("AUTHORS", "libsndfile-AUTHORS.txt")),
    "JUCE": (
        ("LICENSE.md", "JUCE-LICENSE.md"),
        ("modules/juce_audio_processors_headless/format_types/VST3_SDK/LICENSE.txt", "VST3-SDK-MIT.txt"),
        ("modules/juce_graphics/image_formats/jpglib/README", "Independent-JPEG-Group-README.txt"),
        ("modules/juce_graphics/image_formats/pnglib/LICENSE", "libpng-LICENSE.txt"),
        ("modules/juce_core/zip/zlib/LICENSE", "zlib-LICENSE.txt"),
        ("modules/juce_graphics/fonts/harfbuzz/COPYING", "HarfBuzz-COPYING.txt"),
        ("modules/juce_graphics/unicode/sheenbidi/LICENSE", "SheenBidi-Apache-2.0.txt"),
    ),
}


def digest(path):
    with path.open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def source_files():
    tracked = subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT).decode("utf-8")
    return sorted({p for p in tracked.split("\0") if p} | {
        "docs/RELEASING.md",
        "packaging/build-release.ps1",
        "packaging/package-release.py",
        "packaging/release-sources.json",
        "packaging/THIRD_PARTY_NOTICES.txt",
    })


def add_licenses(archive, sources):
    archive.write(ROOT / "LICENSE", "LICENSE")
    archive.write(PACKAGING / "THIRD_PARTY_NOTICES.txt", "THIRD_PARTY_NOTICES.txt")
    for entry in SOURCES:
        for source, name in LICENSE_FILES[entry["name"]]:
            archive.write(sources / entry["directory"] / source, "LICENSES/" + name)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--archives", type=Path, required=True)
    parser.add_argument("--work", type=Path, default=ROOT / "build/sf2palette-release")
    parser.add_argument("--output", type=Path, default=ROOT / "build/distribution")
    parser.add_argument("--version", required=True)
    args = parser.parse_args()
    base = f"SF2Palette-{args.version}"
    bundle = args.work / "plugin/SoundFontMCP_artefacts/Release/VST3/SF2Palette.vst3"
    artifacts = {p.relative_to(bundle).as_posix(): p for p in bundle.rglob("*") if p.is_file()}
    expected = {"SF2Palette.vst3", "libfluidsynth-3.dll", "sndfile.dll"}
    runtime = {p.name for key, p in artifacts.items() if key.startswith("Contents/x86_64-win/")}
    if runtime != expected or "Contents/Resources/moduleinfo.json" not in artifacts:
        raise SystemExit(f"Unexpected files in the release bundle: {sorted(artifacts)}")
    for dll in expected - {"SF2Palette.vst3"}:
        if digest(artifacts[f"Contents/x86_64-win/{dll}"]) != digest(args.work / "runtime/bin" / dll):
            raise SystemExit(f"The bundled {dll} does not match the source build.")
    for entry in SOURCES:
        path = args.archives / entry["file"]
        expected_hash = entry.get("redistributedSha256", entry["sha256"])
        if digest(path) != expected_hash:
            raise SystemExit(f"Unexpected source checksum: {path}")

    args.output.mkdir(parents=True, exist_ok=True)
    binary_name = f"{base}-Windows-x64.zip"
    source_name = f"{base}-Corresponding-Source.zip"
    publication_note = (
        f"SF2Palette {args.version} for Windows x64\n"
        f"Obtain the complete corresponding source at no charge from the same "
        f"release page as this binary. The source archive is {source_name}.\n"
        "Build instructions are in docs/RELEASING.md in that archive.\n"
        "Replace a runtime DLL with a compatible modified build by closing the "
        "DAW and replacing the DLL of the same name in "
        "SF2Palette.vst3/Contents/x86_64-win.\n"
    )
    sources = args.work / "sources"
    with ZipFile(args.output / binary_name, "w", ZIP_DEFLATED) as binary:
        for name, path in sorted(artifacts.items()):
            binary.write(path, f"SF2Palette.vst3/{name}")
        add_licenses(binary, sources)
        binary.writestr("CORRESPONDING-SOURCE.txt", publication_note)
    with ZipFile(args.output / source_name, "w", ZIP_DEFLATED) as source:
        add_licenses(source, sources)
        for name in source_files():
            if name != "LICENSE":
                source.write(ROOT / name, name)
        for entry in SOURCES:
            source.write(args.archives / entry["file"], "vendor/" + entry["file"], compress_type=0)

    with (args.output / f"{base}-SHA256SUMS.txt").open("w", encoding="ascii", newline="\n") as checksums:
        for name in (binary_name, source_name):
            print(f"{digest(args.output / name)}  {name}", file=checksums)


if __name__ == "__main__":
    main()
