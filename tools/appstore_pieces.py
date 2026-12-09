#!/usr/bin/env python3
"""Put some of the fixture pieces (tests/golden/ensemble) into a simulator's Library, for the App Store screenshots.

usage: appstore_pieces.py <app data container> <fixture.piece.json>...

The fixtures are written with ISO 8601 dates and a zero id; the app reads its pieces (Documents/Pieces/<id>.json)
with Foundation's default date encoding, seconds since 2001-01-01. Each piece gets a fresh id and a date a minute
apart, the first listed newest, so the Library lists them in the order given.
"""
import datetime, json, pathlib, sys, uuid

REF = datetime.datetime(2001, 1, 1, tzinfo=datetime.timezone.utc)
NAMES = ["C", "C♯", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B"]   # ComposeModel.noteName


def seconds(s):
    return (datetime.datetime.fromisoformat(s.replace("Z", "+00:00")) - REF).total_seconds()


def dates(x):
    if isinstance(x, dict):
        return {k: (seconds(v) if k == "date" and isinstance(v, str) else dates(v)) for k, v in x.items()}
    if isinstance(x, list):
        return [dates(v) for v in x]
    return x


def main():
    container, files = pathlib.Path(sys.argv[1]), sys.argv[2:]
    folder = container / "Documents" / "Pieces"
    folder.mkdir(parents=True, exist_ok=True)
    now = (datetime.datetime.now(datetime.timezone.utc) - REF).total_seconds()
    for i, f in enumerate(files):
        p = dates(json.loads(pathlib.Path(f).read_text()))
        p["id"] = str(uuid.uuid4()).upper()
        p["date"] = now - 60 * i
        s = p["saved"]                              # the Library's key line, as the app writes it on saving
        if "tonic" in s and "scale" in s:
            p["key"] = f"{NAMES[s['tonic'] % 12]} {s['scale']}"
        (folder / f"{p['id']}.json").write_text(json.dumps(p))
        print(p["name"])


if __name__ == "__main__":
    main()
