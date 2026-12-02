# EBSD Studio：Windows 原生桌面版

採用 **Qt 6 Widgets + Qt WebEngine、C++20 桌面外殼**，保留 Vue 介面、C++23 EBSD 計算與 Python 科學分析／PPT。桌面啟動和執行均不使用 Docker、WSL、Caddy 或 PostgreSQL。

## 路線評估

| 面向 | Qt WebEngine 外殼（本次採用） | 全 Qt／C++ 重寫 |
| --- | --- | --- |
| 功能保留 | 沿用上傳、版本比較、IPF、圖表與 PPT | 需重寫介面、科學分析、圖表及 PPT 排版 |
| 科學結果風險 | 保留既有演算法，可用現有測試比對 | 要為 DefDAP、orix、SciPy 等逐項建立數值等價驗證 |
| 原生體驗 | 原生視窗、工具列、檔案選擇、下載、圖像新視窗 | 可深入整合 Qt Quick／Widgets 與原生圖形 |
| 記憶體及體積 | 需要 Chromium、Python 和 Node 報表執行環境 | 完成全部移植後可減少執行環境；需先實測 |
| 維護 | 同一套網頁介面服務桌面和伺服器 | 原網頁版與桌面版要各自維護或全面替換 |
| 適合目前專案 | 以現有功能完整落地為優先 | 適合另立長期重寫專案，先訂定數值驗收標準 |

這是依目前原始碼所作的工程評估，沒有虛構效能提升倍數或重寫工期。WebEngine 的額外程序與部署資源可參考 [Qt 官方部署說明](https://doc.qt.io/qt-6.8/qtwebengine-deploying.html)；Windows 編譯需求見 [平台說明](https://doc.qt.io/qt-6.8/qtwebengine-platform-notes.html)。

## 執行架構

```text
ebsd_desktop.exe（Qt / C++20）
  ├─ QWebEngineView：載入本機 Vue 頁面
  ├─ Python 子程序：127.0.0.1 隨機埠
  │    ├─ /：Nuxt 靜態檔案與 SPA 路由
  │    ├─ /api/*：現有 FastAPI API
  │    ├─ SQLite：帳號、量測檔、樣品與版本
  │    └─ 報表：DefDAP / orix / python-pptx / Node 共用圖表
  └─ C++ 子程序：127.0.0.1 隨機埠，EbsdLib 計算與圖像
```

Qt 先確認 C++ 健康檢查，再啟動 Python；兩者都就緒後才載入畫面。Windows Job Object 將後端綁定桌面程序生命週期，關閉或異常終止桌面時會清理子程序。工具列可切換資料庫與分析報表，IPF 新視窗與下載沿用同一登入工作階段。

靜態前端由 Python 提供，執行時不需要 Nuxt／Node 網頁伺服器。**Node 仍用於 PPT 的共用 SVG 圖表渲染**，Python 也仍是必要分析環境；此版本不是全 C++ 重寫。

## 本機啟動

一般使用者從 GitHub Releases 下載完整離線安裝程式 `EBSD-Studio-<版本>-win-x64-Setup.exe`，安裝完成後從開始功能表開啟 **EBSD Studio**。版本使用 Asia/Taipei 日期的 CalVer。不需要 `.bat`、Python、Node、Qt SDK、Inkscape 或 Docker；詳細資料見 [安裝包說明](INSTALLER.md)。

以下批次檔僅供原始碼開發環境使用，不是散發給使用者的啟動方式：

```bat
rundesktop.bat
```

或指定獨立資料夾：

```powershell
.\scripts\start-desktop.ps1 -DataDirectory 'E:\EBSD library'
```

第一次在桌面登入頁建立帳號。桌面 SQLite 與既有 Docker／PostgreSQL 是獨立資料庫，此版本不會自動搬移伺服器資料。

預設資料位置由 `QStandardPaths::AppLocalDataLocation` 決定，在 Windows 通常是 `%LOCALAPPDATA%\EBSD\EBSD Studio`。「本機資料」可開啟實際位置，內含：

- `ebsd_store.db`：使用者與 EBSD 原始檔資料。
- `session.secret`：本機登入簽章金鑰，備份資料庫時一起保留。
- `logs/python.log`、`logs/cpp.log`：最近一次啟動的後端記錄。
- `ppt-jobs/`、`work/`：報告與計算暫存。
- `web-profile/`、`web-cache/`：登入與瀏覽器資料。

同一資料夾只能由一個桌面程序開啟。報表工作隨程式關閉而停止，關閉前先完成下載。

## 建置

需求：Windows x64、Visual Studio 2022 C++ 工具、Windows SDK、Python 3.9、Node 24、vcpkg、Qt 6.8+ MSVC x64 SDK（WebEngine、WebChannel、Positioning）。

可在專案內建立隔離工具環境：

```powershell
# 使用已安裝的 Python 3.12 實際執行檔
python -m venv .tools
.\.tools\Scripts\python.exe -m pip install -r scripts/windows-tool-requirements.txt
.\.tools\Scripts\python.exe -m aqt install-qt windows desktop 6.8.3 win64_msvc2022_64 -O .tools/Qt -m qtwebengine qtwebchannel qtpositioning
.\scripts\build-windows.ps1 -VcpkgRoot 'E:\CODE_programming\vcpkg'
```

`-QtRoot` 可指定另外安裝的 Qt SDK。`-SkipDependencies` 只略過 Python／前端套件同步，不略過 C++ 相依檢查。Python 沿用 `py_backend/uv.lock`；前端沿用 `frontend/bun.lock`，避免 npm 重新解析成未驗證的間接套件。CMake 以 3.31.6 驗證；舊版解壓縮器與 CMake 4 對固定的舊 TBB 分別有相容性問題。

Windows SVG 轉 PNG 需要 Cairo DLL。用 `CAIROCFFI_DLL_DIRECTORIES` 指定含 `libcairo-2.dll` 及相依 DLL 的目錄；本機可使用已安裝的 Inkscape `bin`。獨立散發時應將同一組相依庫放進專案根目錄的 `runtime/cairo/`，或設定上述變數。單一 Cairo DLL 不足以執行。

## 模組範圍

- `frontend`、`shared/charts`、`py_backend`、`cpp_backend`：桌面版功能模組。
- Caddy／PostgreSQL：桌面模式由同源靜態服務／SQLite 取代，原 Docker 設定保留。
- Avahi mDNS、Cloudflare tunnel：原網路部署選配，不是桌面相依，也不宣稱已在 Windows 原生測試。
- `ML_backend`／`train`：目前 Git 沒有可執行的訓練或 ML 服務程式，只有被忽略的本機模型／環境／資料；API 沒有呼叫它們，不宣稱推論／訓練已驗證。

開發建置依賴專案資料夾；離線 Setup.exe 會安裝獨立的 Python、科學套件、Cairo、Node、C++ DLL、VC++ CRT、Qt WebEngine 資源與授權資訊。安裝版本直接執行 `EBSD Studio.exe`，與開發環境無關。
