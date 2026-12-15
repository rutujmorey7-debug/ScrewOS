"""python -m screw_store.cli <command>   (init | create-admin <user> <email> | public-key | run)"""
import getpass
import sys

from . import security
from .app import create_app
from .config import Settings


def main(argv):
    cmd = argv[1] if len(argv) > 1 else "run"
    st = Settings()
    app = create_app(st)
    db = app.state.db
    if cmd == "init":
        print("database ready:", st.db_path)
    elif cmd == "public-key":
        print(app.state.signer.public_pem())
    elif cmd == "create-admin":
        user, email = argv[2], argv[3]
        pw = getpass.getpass("Password: ")
        security.check_password_strength(pw)
        db.run("INSERT INTO users(username,email,password_hash,role) VALUES(?,?,?,'admin')", (user, email, security.hash_password(pw)))
        print("admin created")
    elif cmd == "run":
        import argparse
        import uvicorn
        ap = argparse.ArgumentParser()
        ap.add_argument("--host", default="127.0.0.1")
        ap.add_argument("--port", type=int, default=8443)
        ap.add_argument("--ssl-keyfile")
        ap.add_argument("--ssl-certfile")
        a = ap.parse_args(argv[2:])
        uvicorn.run(app, host=a.host, port=a.port, ssl_keyfile=a.ssl_keyfile, ssl_certfile=a.ssl_certfile, log_level="warning")
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
