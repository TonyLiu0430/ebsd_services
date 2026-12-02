"""Stage all application runtimes and build a single offline NSIS installer.

Build tool: .tools/Scripts/python.exe (requires pefile). No build tools, .bat
files, virtualenv launcher or absolute development paths enter the payload.
"""

import argparse
import base64
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import time
import tarfile
import urllib.error
import urllib.request
from datetime import date
from pathlib import Path

import pefile

ROOT = Path(__file__).resolve().parents[1]
NSIS_SHA256 = "c7d27f780ddb6cffb4730138cd1591e841f4b7edb155856901cdf5f214394fa1"


def calver_version(value):
    if not re.fullmatch(r"\d{4}\.\d{2}\.\d{2}\.\d{1,5}", value):
        raise argparse.ArgumentTypeError("Expected Asia/Taipei CalVer YYYY.MM.DD.BUILD")
    year, month, day, build = map(int, value.split("."))
    try:
        date(year, month, day)
    except ValueError as error:
        raise argparse.ArgumentTypeError(str(error)) from error
    if build > 65535:
        raise argparse.ArgumentTypeError("BUILD must be at most 65535 for Windows version resources")
    return value


def run(arguments, **kwargs):
    return subprocess.run([str(value) for value in arguments], check=True, **kwargs)


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def copy(source, destination):
    destination.parent.mkdir(parents=True, exist_ok=True)
    if source.is_dir():
        def ignored(directory, names):
            return [name for name in names if name in {"__pycache__", ".pytest_cache", "_virtualenv.py", "_virtualenv.pth"}
                    or name.endswith((".pyc", ".pyo", ".nbi", ".nbc", ".bat", ".cmd"))
                    or (Path(directory).name == "setuptools" and name.endswith(".exe") and name.startswith(("cli", "gui")))
                    or (Path(directory).name == "pkg_resources" and name == "tests")
                    or (Path(directory).resolve() == python_base / "Lib" and name == "site-packages")]
        shutil.copytree(source, destination, ignore=ignored, dirs_exist_ok=True)
    else:
        shutil.copy2(source, destination)


def imports(path):
    binary = pefile.PE(str(path), fast_load=True)
    try:
        binary.parse_data_directories(directories=[
            pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_IMPORT"],
            pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT"],
        ])
        result = {entry.dll.decode("ascii").lower() for key in ("DIRECTORY_ENTRY_IMPORT", "DIRECTORY_ENTRY_DELAY_IMPORT")
                  for entry in getattr(binary, key, [])}
        return binary.FILE_HEADER.Machine, result
    finally:
        binary.close()


def copy_dll_closure(first, source_directory, destination):
    available = {path.name.lower(): path for path in source_directory.glob("*.dll")}
    pending = [first]
    visited = set()
    while pending:
        source = pending.pop()
        if source.name.lower() in visited:
            continue
        visited.add(source.name.lower())
        copy(source, destination / source.name)
        _, dependencies = imports(source)
        pending.extend(available[name] for name in dependencies if name in available)
    return sorted(visited)


def fetch(url, destination):
    cache = ROOT / ".tools" / "package-notices" / (hashlib.sha256(url.encode()).hexdigest() + ".txt")
    if not cache.is_file():
        cache.parent.mkdir(parents=True, exist_ok=True)
        download_url, _, archive_member = url.partition("#")
        print("Fetching runtime notice:", destination.name, flush=True)
        request = urllib.request.Request(download_url, headers={"User-Agent": "EBSD-Studio-Packager"})
        for attempt in range(4):
            try:
                with urllib.request.urlopen(request, timeout=45) as response:
                    content = response.read()
                break
            except (urllib.error.URLError, TimeoutError) as error:
                if (isinstance(error, urllib.error.HTTPError)
                        and error.code not in {408, 429, 500, 502, 503, 504}) or attempt == 3:
                    raise
                delay = 2 ** (attempt + 1)
                print(f"Retrying runtime notice {destination.name} in {delay}s: {error}", flush=True)
                time.sleep(delay)
        if download_url.startswith("https://chromium.googlesource.com/") and "format=TEXT" in download_url:
            # Gitiles serves raw files as base64 with format=TEXT.
            content = base64.b64decode(content)
        if archive_member:
            with tarfile.open(fileobj=io.BytesIO(content), mode="r:gz") as archive:
                content = archive.extractfile(archive_member).read()
        if len(content) < 40:
            raise RuntimeError(f"Empty runtime notice: {url}")
        cache.write_bytes(content)
    copy(cache, destination)


def audit(stage):
    binaries = [path for path in stage.rglob("*") if path.suffix.lower() in {".dll", ".exe", ".pyd"}]
    included = {path.name.lower() for path in binaries}
    system_dlls = {path.name.lower() for path in (Path(os.environ["SystemRoot"]) / "System32").iterdir()
                   if path.suffix.lower() in {".dll", ".drv", ".cpl"}}
    unresolved = []
    wrong_architecture = []
    for path in binaries:
        machine, dependencies = imports(path)
        if machine != 0x8664:
            wrong_architecture.append(path.relative_to(stage).as_posix())
        for name in dependencies:
            if name in included or name.startswith(("api-ms-win-", "ext-ms-win-")):
                continue
            # VC++ is not part of the baseline OS contract: require it in
            # the package even if this developer machine has it installed.
            if name in system_dlls and not name.startswith(("vcruntime", "msvcp", "concrt", "vccorlib")):
                continue
            unresolved.append({"binary": path.relative_to(stage).as_posix(), "dependency": name})
    result = {"ok": not unresolved and not wrong_architecture, "binaries_checked": len(binaries),
              "unresolved": unresolved, "wrong_architecture": wrong_architecture}
    (stage / "runtime" / "pe-audit.json").write_text(json.dumps(result, indent=2), encoding="utf-8")
    if not result["ok"]:
        raise RuntimeError("Unresolved runtime dependencies: " + json.dumps(result))
    return result


def nsis_escape(value):
    return str(value).replace("$", "$$").replace('"', '$\\"')


def main():
    global python_base
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", required=True, type=calver_version, help="Asia/Taipei CalVer YYYY.MM.DD.BUILD")
    parser.add_argument("--desktop-exe", type=Path, default=ROOT / "desktop/build/package/Release/ebsd_desktop.exe")
    parser.add_argument("--qt", type=Path, default=ROOT / ".tools/Qt/6.8.3/msvc2022_64")
    parser.add_argument("--cairo", type=Path, default=Path(os.environ.get("ProgramFiles", "C:/Program Files")) / "Inkscape/bin")
    parser.add_argument("--nsis", type=Path, default=ROOT / ".tools/nsis-download/nsis-3.11/makensis.exe")
    parser.add_argument("--crt", type=Path, default=Path("C:/Program Files/Microsoft Visual Studio/2022/Community/VC/Redist/MSVC/14.44.35112/x64/Microsoft.VC143.CRT"))
    parser.add_argument("--finish-stage", type=Path, help="Resume notices/audit/compiler steps for an already staged bundle")
    parser.add_argument("--stage-only", action="store_true", help="Prepare and audit the payload without compressing an installer")
    args = parser.parse_args()
    nsis_zip = args.nsis.parent.parent / "nsis-3.11.zip"
    if not nsis_zip.is_file() or sha256(nsis_zip) != NSIS_SHA256:
        raise RuntimeError("NSIS compiler archive does not match the pinned SHA256")
    venv_python = ROOT / "py_backend/.venv/Scripts/python.exe"
    info = json.loads(subprocess.check_output([str(venv_python), "-c", "import sys,json; print(json.dumps({'base':sys.base_prefix,'version':sys.version.split()[0]}))"], text=True))
    python_base = Path(info["base"]).resolve()
    if args.finish_stage:
        stage = args.finish_stage.resolve()
        if not stage.is_relative_to(ROOT / "dist") or not (stage / "runtime/python/python.exe").is_file():
            raise RuntimeError("--finish-stage must be an existing staged runtime inside this repository's dist")
        finish_package(stage, args, info)
        return
    stage = ROOT / "dist" / ("stage-" + str(time.time_ns())) / "EBSD Studio"
    stage.mkdir(parents=True)
    print(f"Staging complete offline runtime: {stage}", flush=True)

    copy(args.desktop_exe, stage / "EBSD Studio.exe")
    (stage / "qt.conf").write_text("[Paths]\nPrefix=.\nPlugins=.\n", encoding="ascii")
    run([args.qt / "bin/windeployqt.exe", "--release", "--no-translations", "--no-compiler-runtime",
         "--skip-plugin-types", "position,qmltooling", stage / "EBSD Studio.exe"])

    print("Copying standalone CPython and all locked scientific packages…", flush=True)
    python_dir = stage / "runtime/python"
    for name in ("python.exe", "pythonw.exe", "python3.dll", "python39.dll", "DLLs", "Lib", "tcl", "LICENSE.txt", "BUILD"):
        source = python_base / name
        if source.exists():
            copy(source, python_dir / name)
    copy(ROOT / "py_backend/.venv/Lib/site-packages", python_dir / "Lib/site-packages")
    # An isolated relocatable interpreter: ignore system Python, PYTHONPATH,
    # registry/user packages and the current working directory.
    (python_dir / "python39._pth").write_text("DLLs\nLib\nLib/site-packages\n../../py_backend\nimport site\n", encoding="ascii")
    copy(ROOT / "py_backend/app", stage / "py_backend/app")
    copy(ROOT / "py_backend/assets", stage / "py_backend/assets")
    copy(ROOT / "frontend/.output/public", stage / "frontend/.output/public")
    copy(ROOT / "shared/charts/src", stage / "shared/charts/src")
    copy(ROOT / "shared/charts/bin", stage / "shared/charts/bin")
    copy(ROOT / "shared/charts/package.json", stage / "shared/charts/package.json")

    print("Copying Node, C++ service, VC++ runtime and Cairo dependency closure…", flush=True)
    node = Path(shutil.which("node.exe") or "")
    if not node.is_file():
        raise RuntimeError("Build machine Node executable is missing")
    node_version = subprocess.check_output([str(node), "--version"], text=True).strip()
    copy(node, stage / "runtime/node/node.exe")
    cpp_bin = ROOT / "cpp_backend/build/windows/Release"
    copy(cpp_bin / "ebsd_cpp_backend.exe", stage / "runtime/cpp/ebsd_cpp_backend.exe")
    for source in (ROOT / "cpp_backend/vcpkg_installed/x64-windows/bin").glob("*.dll"):
        copy(source, stage / "runtime/cpp" / source.name)
    crt_files = list(args.crt.glob("*.dll"))
    if not crt_files:
        raise RuntimeError("Specify --crt pointing to the x64 MSVC redistributable CRT directory")
    for directory in (stage, python_dir, stage / "runtime/cpp", stage / "runtime/node"):
        for source in crt_files:
            copy(source, directory / source.name)
    cairo_dlls = copy_dll_closure(args.cairo / "libcairo-2.dll", args.cairo, stage / "runtime/cairo")

    finish_package(stage, args, info)


def finish_package(stage, args, info):
    fixtures = stage / "runtime/python/Lib/site-packages/pkg_resources/tests"
    if fixtures.is_dir():
        if not fixtures.resolve().is_relative_to(stage.resolve()):
            raise RuntimeError("Package test fixtures resolved outside the staging directory")
        shutil.rmtree(fixtures)
    # Python's optional IDLE/venv developer tools contain batch templates;
    # none are needed by the desktop runtime or included in the installer.
    for script in stage.rglob("*"):
        if script.is_file() and script.suffix.lower() in {".bat", ".cmd"}:
            script.unlink()
    # Entry-point launcher templates are build tooling, not application runtime.
    # Drop the unused x86/ARM64 templates as well when resuming an older stage.
    for template in (stage / "runtime/python/Lib/site-packages/setuptools").glob("*.exe"):
        if template.name.startswith(("cli", "gui")):
            template.unlink()
    node_version = subprocess.check_output([str(stage / "runtime/node/node.exe"), "--version"], text=True).strip()
    cairo_dlls = sorted(path.name.lower() for path in (stage / "runtime/cairo").glob("*.dll"))

    print("Collecting runtime notices and provenance…", flush=True)
    notices = stage / "licenses"
    copy(python_base / "LICENSE.txt", notices / "Python-PSF.txt")
    copy(ROOT / "py_backend/uv.lock", notices / "python-uv.lock")
    copy(ROOT / "frontend/bun.lock", notices / "frontend-bun.lock")
    copy(ROOT / "cpp_backend/vcpkg.json", notices / "cpp-vcpkg.json")
    copy(ROOT / "cpp_backend/vcpkg-configuration.json", notices / "cpp-vcpkg-configuration.json")
    copy(args.qt / "sbom", notices / "Qt-SBOM")
    copy(args.nsis.parent / "COPYING", notices / "NSIS-COPYING.txt")
    for directory in (ROOT / "cpp_backend/vcpkg_installed/x64-windows/share").iterdir():
        for source in directory.glob("copyright*"):
            copy(source, notices / "C++" / directory.name / source.name)
    source_notices = {
        "Node-LICENSE.txt": f"https://raw.githubusercontent.com/nodejs/node/{node_version}/LICENSE",
        "Qt-LGPL-3.0.txt": "https://raw.githubusercontent.com/qt/qtbase/v6.8.3/LICENSES/LGPL-3.0-only.txt",
        "Qt-GPL-3.0.txt": "https://raw.githubusercontent.com/qt/qtbase/v6.8.3/LICENSES/GPL-3.0-only.txt",
        "Qt-GPL-2.0.txt": "https://raw.githubusercontent.com/qt/qtbase/v6.8.3/LICENSES/GPL-2.0-only.txt",
        "Cairo-COPYING.txt": "https://gitlab.freedesktop.org/cairo/cairo/-/raw/1.18.2/COPYING",
        "LGPL-2.1.txt": "https://raw.githubusercontent.com/gcc-mirror/gcc/releases/gcc-14.2.0/COPYING.LIB",
        "GCC-Runtime-Exception.txt": "https://raw.githubusercontent.com/gcc-mirror/gcc/releases/gcc-14.2.0/COPYING.RUNTIME",
        "Chromium-LICENSE.txt": "https://chromium.googlesource.com/chromium/src/+/122.0.6261.171/LICENSE?format=TEXT",
        "Qt-WebEngine-third-party.html": "https://doc.qt.io/qt-6.8/qtwebengine-licensing.html",
        "Pixman-COPYING.txt": "https://gitlab.freedesktop.org/pixman/pixman/-/raw/pixman-0.44.0/COPYING",
        "Fontconfig-COPYING.txt": "https://gitlab.freedesktop.org/fontconfig/fontconfig/-/raw/2.15.0/COPYING",
        "FreeType-FTL.txt": "https://raw.githubusercontent.com/freetype/freetype/VER-2-13-3/docs/FTL.TXT",
        "HarfBuzz-COPYING.txt": "https://raw.githubusercontent.com/harfbuzz/harfbuzz/10.2.0/COPYING",
        "Expat-COPYING.txt": "https://raw.githubusercontent.com/libexpat/libexpat/R_2_6_4/expat/COPYING",
        "libpng-LICENSE.txt": "https://raw.githubusercontent.com/pnggroup/libpng/v1.6.47/LICENSE",
        "zlib-LICENSE.txt": "https://raw.githubusercontent.com/madler/zlib/v1.3.1/LICENSE",
        "Brotli-LICENSE.txt": "https://raw.githubusercontent.com/google/brotli/v1.1.0/LICENSE",
        "bzip2-LICENSE.txt": "https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz#bzip2-1.0.8/LICENSE",
        "Graphite2-COPYING.txt": "https://raw.githubusercontent.com/silnrsi/graphite/1.3.14/COPYING",
        "PCRE2-LICENCE.txt": "https://raw.githubusercontent.com/PCRE2Project/pcre2/pcre2-10.44/LICENCE",
        "Winpthreads-COPYING.txt": "https://raw.githubusercontent.com/mingw-w64/mingw-w64/v12.0.0/mingw-w64-libraries/winpthreads/COPYING",
    }
    for name, url in source_notices.items():
        fetch(url, notices / name)
    copy(ROOT / "desktop/packaging/THIRD_PARTY_NOTICES.txt", notices / "README.txt")
    (notices / "notice-sources.json").write_text(json.dumps(source_notices, indent=2), encoding="utf-8")

    print("Auditing every shipped native binary…", flush=True)
    pe_audit = audit(stage)
    (stage / "ebsd-package.ini").write_text("[Product]\nId=EBSD-Studio-Desktop-7B592E71\nVersion=" + args.version + "\n", encoding="ascii")
    entries = [{"path": path.relative_to(stage).as_posix(), "size": path.stat().st_size, "sha256": sha256(path)}
               for path in sorted(stage.rglob("*")) if path.is_file() and path != stage / "runtime/manifest.json"]
    manifest = {"version": args.version, "architecture": "windows-x64", "python": info["version"],
                "node": node_version, "qt": "6.8.3", "cairo_dlls": cairo_dlls,
                "pe_audit": pe_audit, "files": entries}
    (stage / "runtime/manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    delete_manifest = stage.parent / "uninstall-files.nsh"
    lines = [f'Delete "$INSTDIR\\{nsis_escape(path.relative_to(stage))}"' for path in sorted(stage.rglob("*")) if path.is_file()]
    lines += [f'RMDir "$INSTDIR\\{nsis_escape(path.relative_to(stage))}"' for path in sorted(
        (path for path in stage.rglob("*") if path.is_dir()), key=lambda path: len(path.parts), reverse=True)]
    delete_manifest.write_text("\n".join(lines) + "\n", encoding="utf-8-sig")
    if args.stage_only:
        print(json.dumps({"stage": str(stage), "pe_audit": pe_audit, "payload_files": len(entries) + 1}, indent=2), flush=True)
        return
    output = ROOT / "dist" / f"EBSD-Studio-{args.version}-win-x64-Setup.exe"
    pending = output.with_name(output.stem + ".building.exe")
    print(f"Compressing installer ({sum(item['size'] for item in entries) / 1024**2:.1f} MiB payload)…", flush=True)
    max_payload_path = max(len(item["path"]) + 1 for item in entries)
    run([args.nsis, "/V2", f"/DPAYLOAD={stage}", f"/DOUTPUT={pending}", f"/DMAX_PAYLOAD_PATH={max_payload_path}",
         f"/DDELETE_MANIFEST={delete_manifest}", f"/DAPP_VERSION={args.version}", ROOT / "desktop/packaging/installer.nsi"])
    pending.replace(output)
    result = {"installer": str(output), "sha256": sha256(output), "size": output.stat().st_size,
              "stage": str(stage), "payload_files": len(entries) + 1, "payload_bytes": sum(item["size"] for item in entries),
              "pe_audit": pe_audit, "version": args.version}
    (ROOT / "dist/package-build.json").write_text(json.dumps(result, indent=2), encoding="utf-8")
    (output.parent / (output.name + ".sha256")).write_text(result["sha256"] + "  " + output.name + "\n", encoding="ascii")
    print(json.dumps(result, indent=2), flush=True)


if __name__ == "__main__":
    main()
