from __future__ import annotations

import json
import logging
import os
import threading
from datetime import datetime
from pathlib import Path
from typing import Any, Optional, TextIO

from unrealmcp.paths import saved_dir

MAX_JSON_CHARS = 64 * 1024
_TRUNCATION_MARK = "...truncated"
_LOGGER_NAME = "unrealmcp.exec"

_configured = False
_config_lock = threading.Lock()


def default_log_dir() -> Path:
    env = os.environ.get("UNREALMCP_LOG_DIR")
    if env:
        return Path(env)
    return saved_dir() / "UnrealMCP_Py"


def compact_json(value: Any) -> str:
    return compact_json_with_size(value)[0]


def compact_json_with_size(value: Any) -> tuple[str, int]:
    """Return the log text and the untruncated UTF-8 byte size."""
    try:
        text = json.dumps(value, ensure_ascii=False, separators=(",", ":"), default=str)
    except Exception:
        text = str(value)
    size = len(text.encode("utf-8"))
    if len(text) > MAX_JSON_CHARS:
        return text[:MAX_JSON_CHARS] + _TRUNCATION_MARK, size
    return text, size


class _HourlyFileHandler(logging.Handler):
    def __init__(self, log_dir: Path) -> None:
        super().__init__()
        self.log_dir = log_dir
        self._current_hour: Optional[str] = None
        self._stream: Optional[TextIO] = None

    def emit(self, record: logging.LogRecord) -> None:
        try:
            hour_key = datetime.fromtimestamp(record.created).strftime("%Y%m%d-%H")
            if hour_key != self._current_hour or self._stream is None:
                self._reopen(hour_key)
            assert self._stream is not None
            self._stream.write(self.format(record) + "\n")
            self._stream.flush()
        except Exception:
            pass

    def _reopen(self, hour_key: str) -> None:
        if self._stream is not None:
            try:
                self._stream.close()
            except OSError:
                pass
            self._stream = None
        self.log_dir.mkdir(parents=True, exist_ok=True)
        path = self.log_dir / f"{hour_key}.log"
        self._stream = open(path, "a", encoding="utf-8")
        self._current_hour = hour_key

    def close(self) -> None:
        if self._stream is not None:
            try:
                self._stream.close()
            except OSError:
                pass
            self._stream = None
        super().close()


class _TimestampFormatter(logging.Formatter):
    def formatTime(self, record: logging.LogRecord, datefmt: Optional[str] = None) -> str:
        created = datetime.fromtimestamp(record.created)
        return created.strftime("%Y-%m-%d %H:%M:%S.") + f"{int(record.msecs):03d}"


def _ensure_logger() -> logging.Logger:
    global _configured
    logger = logging.getLogger(_LOGGER_NAME)
    if _configured:
        return logger
    with _config_lock:
        if _configured:
            return logger
        logger.setLevel(logging.INFO)
        logger.propagate = False
        handler = _HourlyFileHandler(default_log_dir())
        handler.setFormatter(_TimestampFormatter("%(asctime)s %(message)s"))
        logger.addHandler(handler)
        _configured = True
    return logger


def log_info(message: str) -> None:
    try:
        _ensure_logger().info(message)
    except Exception:
        pass
