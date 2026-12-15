import sqlite3
import threading
from pathlib import Path

MIG_DIR = Path(__file__).parent / "migrations"


class Database:
    """Thin SQLite wrapper: one connection per thread, WAL, foreign keys, forward-only SQL migrations."""

    def __init__(self, path: Path):
        self.path = path
        self._local = threading.local()
        path.parent.mkdir(parents=True, exist_ok=True)
        self.migrate()

    @property
    def conn(self) -> sqlite3.Connection:
        c = getattr(self._local, "c", None)
        if c is None:
            c = sqlite3.connect(self.path, timeout=15)
            c.row_factory = sqlite3.Row
            c.execute("PRAGMA foreign_keys=ON")
            c.execute("PRAGMA journal_mode=WAL")
            self._local.c = c
        return c

    def migrate(self) -> list[str]:
        c = self.conn
        c.execute("CREATE TABLE IF NOT EXISTS schema_migrations(name TEXT PRIMARY KEY, applied_at TEXT DEFAULT CURRENT_TIMESTAMP)")
        done = {r[0] for r in c.execute("SELECT name FROM schema_migrations")}
        applied = []
        for f in sorted(MIG_DIR.glob("*.sql")):
            if f.name in done:
                continue
            c.executescript("BEGIN;" + f.read_text() + f"INSERT INTO schema_migrations(name) VALUES('{f.name}');COMMIT;")
            applied.append(f.name)
        return applied

    def one(self, sql, args=()):
        return self.conn.execute(sql, args).fetchone()

    def all(self, sql, args=()):
        return self.conn.execute(sql, args).fetchall()

    def run(self, sql, args=()):
        cur = self.conn.execute(sql, args)
        self.conn.commit()
        return cur

    def close(self):
        c = getattr(self._local, "c", None)
        if c:
            c.close()
            self._local.c = None
