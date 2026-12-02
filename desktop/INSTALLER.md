# EBSD Studio 離線安裝程式

交付檔案：[EBSD-Studio-0.1.0-win-x64-Setup.exe](../dist/EBSD-Studio-0.1.0-win-x64-Setup.exe)。這是一個包含所有應用程式 runtime 的 Windows x64 安裝程式，不是批次檔或需要先部署服務的啟動器。

2026-11-10 建置：安裝檔 331,072,502 bytes（約 331 MB），解壓後 runtime 約 877 MiB；內含 13,830 個檔案，479 個 x64 原生二進位檔相依檢查通過。SHA256 見安裝檔旁的 [校驗檔](../dist/EBSD-Studio-0.1.0-win-x64-Setup.exe.sha256)。

## 使用方式

1. 執行 Setup.exe，選擇安裝目錄並完成安裝。
2. 從開始功能表開啟 **EBSD Studio**，或直接執行安裝目錄的 `EBSD Studio.exe`。
3. 第一次使用時在登入頁建立本機帳號。

預設安裝在 `%LOCALAPPDATA%\Programs\EBSD Studio`，供目前 Windows 使用者使用，不要求管理員權限。安裝與啟動不會下載其他 runtime，不需要 Python、Node、Qt SDK、Inkscape、PostgreSQL、Docker、WSL 或 PowerShell 啟動腳本。

資料庫／報告工作／登入金鑰保留在 `%LOCALAPPDATA%\EBSD\EBSD Studio`，可由工具列「本機資料」開啟。安裝目錄與使用者資料分開；解除安裝保留本機資料。若開發版仍開著同一份本機資料，先正常關閉舊視窗，再開啟安裝版。

## 內附內容

| Runtime | 內容 |
| --- | --- |
| Qt 6.8.3 | Widgets、WebEngine、Chromium helper／資源、平台與影像插件 |
| CPython 3.9.24 | 可搬移的獨立解譯器與標準函式庫；不使用 venv 啟動器 |
| Python 分析 | 專案鎖定的 NumPy、SciPy、DefDAP、orix、Numba／LLVM、python-pptx 等套件與原生庫 |
| Node 24.15.0 | 專供共用報表圖表渲染，不需要 npm 或網頁開發伺服器 |
| C++ 後端 | EBSD 計算程式與 EbsdLib、HDF5、TBB 等動態函式庫 |
| Cairo | Cairo 與遞迴分析取得的 19 個相依 DLL，無須另外安裝 Inkscape |
| VC++ CRT | 隨附於各執行程序旁的 x64 redistributable DLL，無須另跑 runtime 安裝程式 |

Python 使用 `python39._pth` 限制載入路徑，只讀取安裝目錄內的標準庫、套件與程式碼，忽略系統 Python、登錄設定、`PYTHONPATH` 與使用者套件。Node／Cairo 使用明確的內附路徑。字型與 Matplotlib 快取寫入使用者資料夾；Numba 使用 `%LOCALAPPDATA%\EBSD\Cache\<資料夾識別碼>` 的較短路徑，避免 Windows 長檔名限制。這些快取不改動安裝檔案。Windows 自身的系統 DLL 與字型仍由作業系統提供。

授權文字、套件版本、Qt SBOM 及來源資訊在安裝目錄的 `licenses/`；每個檔案的 SHA256 和 runtime 資訊在 `runtime/manifest.json`。沒有將模型、量測資料、登入金鑰、資料庫、`.env`、開發工具或 `.bat`／`.cmd` 啟動檔放入安裝包。

## 封裝

### GitHub Actions 自動建置

推送或合併到 `main` 後，[Build Windows installer](../.github/workflows/build-windows-installer.yml) 會在 Windows x64 runner 自動建置 C++ 後端、桌面前端、Qt 主程式及完整離線安裝包。也可以在 GitHub 的 **Actions → Build Windows installer → Run workflow** 手動觸發。

建置成功後，開啟該次執行的 **Artifacts → EBSD-Studio-windows-x64**，下載並解壓縮，即可取得 `EBSD-Studio-0.1.0-win-x64-Setup.exe`、對應的 `.sha256` 與 `package-build.json`。Artifacts 保留 30 天；每次執行的摘要會列出來源 commit、安裝包 SHA256 和原生相依檢查數量。

CI 會建立隔離工具環境，安裝固定版本的 Qt、Node、vcpkg 和提供 Cairo 的 Inkscape，並自動尋找 runner 的 Visual Studio 2022 x64 CRT。Python 與前端套件沿用現有 lockfile；Qt SDK 與 C++ 相依二進位會快取。此流程不需要額外設定 secrets，既有 ARM64 Docker 建置／部署流程會繼續獨立執行。

### 本機封裝

維護者可執行：

```powershell
.\scripts\package-windows.ps1
```

此命令重新編譯封裝版 Qt 主程式、建立全新 staging 目錄、收集 runtime／授權資訊、掃描 PE 相依並壓縮 Setup.exe。初次建立工具環境使用 `scripts/windows-tool-requirements.txt`。需要重建 C++／前端時加上 `-RebuildNative`；維護者也可指定 `-QtRoot`、`-CairoDirectory`、`-CrtDirectory`。

封裝使用固定 SHA256 的 NSIS 3.11 編譯器 ZIP，從 Tauri 官方保存的原版 NSIS 發行檔取得。安裝本身不需要 NSIS、PowerShell 或任何編譯工具。

產物包含 [封裝資訊](../dist/package-build.json) 與安裝檔旁的 `.sha256`，位於被 Git 忽略的 `dist/`。安裝包目前未加數位簽章，尚未在全新 Windows 虛擬機驗證。

已知效能限制：首次新安裝啟動曾約 169 秒，後續啟動較快。差異原因尚未定位，首次啟動仍待效能優化。
