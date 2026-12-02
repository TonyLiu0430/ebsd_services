"""Single-origin static UI + API server for the native Qt host.

Run with ``python -m app.desktop --port PORT`` from py_backend. Node is only
needed by the existing report chart renderer, not as a frontend server.
"""

import argparse
import os
from contextlib import asynccontextmanager
from pathlib import Path

from app.desktop_runtime import configure_desktop_environment


def create_app():
    configure_desktop_environment()
    # This import must follow environment/DLL configuration.
    from fastapi import FastAPI, Request
    from fastapi.responses import FileResponse
    from fastapi.staticfiles import StaticFiles
    from starlette.exceptions import HTTPException as StarletteHTTPException
    from app.main import app as api, startup, shutdown

    public = Path(os.environ["EBSD_FRONTEND_DIR"]).resolve()
    if not (public / "index.html").is_file():
        raise RuntimeError("Desktop frontend is missing. Run: npm run generate:desktop (in frontend)")

    class SpaFiles(StaticFiles):
        async def get_response(self, path, scope):
            try:
                return await super().get_response(path, scope)
            except StarletteHTTPException as exc:
                # Vue history routing needs index.html on direct navigation.
                # Missing assets and API endpoints must keep their real 404s.
                if exc.status_code == 404 and "." not in Path(path).name and not path.startswith("api/"):
                    accept = dict(scope.get("headers", [])).get(b"accept", b"")
                    if b"text/html" in accept:
                        return FileResponse(public / "index.html")
                raise

    @asynccontextmanager
    async def lifespan(_app):
        startup()
        try:
            yield
        finally:
            shutdown()

    desktop = FastAPI(lifespan=lifespan, docs_url=None, redoc_url=None, openapi_url=None)

    @desktop.middleware("http")
    async def same_origin(request: Request, call_next):
        # A local web page must not be able to POST into the desktop account.
        origin = request.headers.get("origin")
        if origin and origin != str(request.base_url).rstrip("/"):
            from fastapi.responses import JSONResponse
            return JSONResponse({"detail": "Cross-origin requests are disabled"}, status_code=403)
        return await call_next(request)

    desktop.mount("/api", api)
    desktop.mount("/", SpaFiles(directory=str(public), html=True))
    return desktop


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=8000)
    args = parser.parse_args()
    if not 1 <= args.port <= 65535:
        parser.error("--port must be between 1 and 65535")
    import uvicorn
    uvicorn.run(create_app(), host="127.0.0.1", port=args.port, workers=1)


if __name__ == "__main__":
    main()
