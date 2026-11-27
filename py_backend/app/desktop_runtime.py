"""Configure the standalone runtime before importing scientific/native modules."""

import os
import secrets
import ctypes
import hashlib
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path
from typing import List


# Keep the handles alive: closing them removes the Windows DLL search paths.
_dll_handles: List[object] = []


def configure_native_libraries() -> None:
    if os.name != "nt":
        return
    # Bound native worker-pool creation on Windows; report jobs already run
    # in their own worker and do not need a full BLAS pool during import.
    os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")
    os.environ.setdefault("OMP_NUM_THREADS", "1")
    directories = os.getenv("CAIROCFFI_DLL_DIRECTORIES", "")
    root = Path(__file__).resolve().parents[2]
    if (root / "runtime" / "python" / "python.exe").is_file():
        bundled_cairo = root / "runtime" / "cairo"
        if not (bundled_cairo / "libcairo-2.dll").is_file():
            raise RuntimeError("Bundled Cairo runtime is missing; reinstall EBSD Studio")
        directories = str(bundled_cairo)
        os.environ["CAIROCFFI_DLL_DIRECTORIES"] = directories
    if not directories:
        candidates = [
            root / "runtime" / "cairo",
            root / ".tools" / "cairo",
            Path(os.getenv("ProgramFiles", "C:/Program Files")) / "Inkscape" / "bin",
        ]
        directories = ";".join(str(path) for path in candidates if (path / "libcairo-2.dll").is_file())
        if directories:
            # Choose one Cairo distribution to avoid loading incompatible DLLs.
            directories = directories.split(";")[0]
            os.environ["CAIROCFFI_DLL_DIRECTORIES"] = directories
    for directory in filter(None, directories.split(";")):
        _dll_handles.append(os.add_dll_directory(directory))
        cairo = Path(directory) / "libcairo-2.dll"
        if cairo.is_file():
            # CFFI's basename lookup does not consistently use AddDllDirectory
            # on Windows. Preload the selected library by its absolute path.
            _dll_handles.append(ctypes.WinDLL(str(cairo)))


def configure_desktop_environment() -> Path:
    root = Path(__file__).resolve().parents[2]
    default_data = Path(os.getenv("LOCALAPPDATA", str(Path.home() / ".local" / "share"))) / "EBSD Desktop"
    data = Path(os.getenv("EBSD_DATA_DIR", str(default_data))).resolve()
    data.mkdir(parents=True, exist_ok=True)
    # Desktop databases are independent from Docker/PostgreSQL deployments.
    os.environ["DATABASE_URL"] = "sqlite:///" + (data / "ebsd_store.db").as_posix()
    os.environ["COOKIE_SECURE"] = "false"
    os.environ["PPT_JOB_DIR"] = str(data / "ppt-jobs")
    secret_file = data / "session.secret"
    try:
        with secret_file.open("x", encoding="ascii") as stream:
            stream.write(secrets.token_hex(32))
        secret_file.chmod(0o600)
    except FileExistsError:
        pass
    secret = secret_file.read_text(encoding="ascii").strip()
    if len(secret) < 64:
        raise RuntimeError("Desktop session.secret is invalid; restore it from your local backup")
    os.environ["JWT_SECRET"] = secret
    os.environ.setdefault("CPP_BACKEND_URL", "http://127.0.0.1:8080")
    os.environ.setdefault("EBSD_FRONTEND_DIR", str(root / "frontend" / ".output" / "public"))
    os.environ.setdefault("MPLBACKEND", "Agg")
    # Numba 0.60 adds long source/function names to its cache filenames.
    # Keeping them below a long custom library path can exceed MAX_PATH.
    # Use a short per-library user cache instead of changing Windows settings.
    cache_key = hashlib.sha256(str(data).encode("utf-8")).hexdigest()[:12]
    cache_base = Path(os.getenv("LOCALAPPDATA", tempfile.gettempdir())) / "EBSD" / "Cache" / cache_key
    cache_base.mkdir(parents=True, exist_ok=True)
    os.environ["NUMBA_CACHE_DIR"] = str(cache_base / "numba")
    os.environ["MPLCONFIGDIR"] = str(data / "cache" / "matplotlib")
    if (root / "runtime" / "python" / "python.exe").is_file():
        node = root / "runtime" / "node" / "node.exe"
        if not node.is_file():
            raise RuntimeError("Bundled Node runtime is missing; reinstall EBSD Studio")
        os.environ["EBSD_NODE_EXECUTABLE"] = str(node)
        font_cache = data / "cache" / "fontconfig"
        font_cache.mkdir(parents=True, exist_ok=True)
        config = ET.Element("fontconfig")
        ET.SubElement(config, "dir").text = (Path(os.environ.get("WINDIR", "C:/Windows")) / "Fonts").as_posix()
        ET.SubElement(config, "cachedir").text = font_cache.as_posix()
        font_config = font_cache / "fonts.conf"
        ET.ElementTree(config).write(font_config, encoding="utf-8", xml_declaration=True)
        os.environ["FONTCONFIG_FILE"] = str(font_config)
    configure_native_libraries()
    return data
