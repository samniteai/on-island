"""Run with python3 on macOS. Uses temporary homes, synthetic XML/DAT and silent WAVs."""
from pathlib import Path
import json
import os
import struct
import subprocess
import tempfile
import unicodedata
import wave
import xml.etree.ElementTree as ET

qa = Path(__file__).resolve().parent
src = qa.parent / "Source" / "IslandCore"


def silent(path):
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as output:
        output.setparams((1, 2, 44100, 0, "NONE", "none"))
        output.writeframes(bytes(44100 * 8 * 2))
    return path


def analysis(folder, track):
    def section(tag, header, data):
        return tag + struct.pack(">II", 12 + len(header), 12 + len(header) + len(data)) + header + data

    name = (str(track) + "\0").encode("utf-16-be")
    path = section(b"PPTH", struct.pack(">I", len(name)), name)
    grid = section(b"PQTZ", struct.pack(">III", 0, 0, 16),
                   b"".join(struct.pack(">HHI", i % 4 + 1, 12000, 500 * i) for i in range(16)))
    dest = folder / "001" / "ANLZ0000.DAT"
    dest.parent.mkdir(parents=True)
    dest.write_bytes(section(b"PMAI", b"", path + grid))


def export(path, locations):
    path.parent.mkdir(parents=True, exist_ok=True)
    root = ET.Element("DJ_PLAYLISTS", Version="1.0.0")
    tracks = ET.SubElement(root, "COLLECTION", Entries=str(len(locations)))
    for i, location in enumerate(locations, 1):
        row = ET.SubElement(tracks, "TRACK", TrackID=str(i), Location=location, Name=f"Export {i}",
                            Artist="A & B", TotalTime="8", Rating="204", AverageBpm="120", Tonality="8A")
        ET.SubElement(row, "TEMPO", Bpm="120", Inizio="0.25", Battito="3")
        ET.SubElement(row, "POSITION_MARK", Num="0", Type="0", Start="2.000")
    parent = ET.SubElement(ET.SubElement(root, "PLAYLISTS"), "NODE", Type="0", Name="ROOT")
    folder = ET.SubElement(parent, "NODE", Type="0", Name="Été & Noël")
    playlist = ET.SubElement(folder, "NODE", Type="1", Name="Warm-up", KeyType="0")
    for key in ("1", "2", "3", "4", "1", "5", "6"):
        ET.SubElement(playlist, "TRACK", Key=key)
    playlist = ET.SubElement(folder, "NODE", Type="1", Name="Locations", KeyType="1")
    for url in reversed(locations):
        ET.SubElement(playlist, "TRACK", Key=url)
    path.write_bytes(b"\xef\xbb\xbf" + ET.tostring(root, encoding="utf-8", xml_declaration=True))
    return path


def uri(file):
    # Use decomposed Unicode as well as percent-encoded spaces, #, + and %.
    return Path(unicodedata.normalize("NFD", str(file))).as_uri().replace("file:///", "file://localhost/")


with tempfile.TemporaryDirectory(prefix="island-fresh-") as temporary:
    work = Path(temporary).resolve()
    check = work / "check"
    subprocess.run(["xcrun", "clang++", "-std=c++20", "-O1", "-fblocks", "-fno-objc-arc", "-fno-exceptions",
                    "-Wall", "-Wextra", "-Werror", "-I", src, qa / "import.mm",
                    *(src / f"Island{name}.mm" for name in ("Audio", "Library", "Analysis", "XML")),
                    "-framework", "AudioToolbox", "-framework", "Foundation", "-lsqlite3", "-o", check],
                   check=True)
    home = work / "New visitor"
    home.mkdir()
    index = home / "Index/crate.json"

    def visit(*choices, flags=None):
        info = json.loads(subprocess.check_output([check, home, *(choices or ("",))], timeout=30,
                          env=dict(os.environ, HOME=str(home), CFFIXED_USER_HOME=str(home), TMPDIR=str(work))))
        if flags is not None:
            assert (info["rekordbox"], info["xml"], info["analysis"]) == flags, info
        return info["scans"] if len(choices) > 1 else info["scans"][0]

    def titles(result):
        assert result["updated"] and not result["invalidated"], result
        return [song["title"] for song in result["decoded"]]

    assert not visit(flags=(False, False, False))["updated"]
    root = home / "Library/Pioneer/rekordbox"
    root.mkdir(parents=True)
    marker = root / "master.db"
    marker.write_bytes(b"installation marker only")
    marker.chmod(0)
    assert not visit(flags=(True, False, False))["updated"]
    assert not visit(marker)["updated"] and not index.exists()
    print("PASS fresh user and installation marker without a readable database")

    data = root / "share/PIONEER/USBANLZ"
    analysis(data, silent(home / "Music/Analysis.wav"))
    assert titles(visit(flags=(True, False, True))) == ["Analysis"]
    a = silent(home / "Music/Café + 100% #1.wav")
    b = silent(home / "Music/Résumé & Mix.WAV")
    locations = [uri(a), "streaming://example/track", str(b), uri(home / "Music/Missing.wav"),
                 uri(a), "file://untrusted.invalid" + str(a)]
    xml = export(home / "Music/rekordbox.xml", locations)
    original = xml.read_bytes()
    result = visit(flags=(True, True, True))
    assert titles(result) == ["Export 1", "Export 3", "Analysis"]
    assert "3 SKIPPED" in result["message"], result
    assert result["decoded"][0]["beats"][0] == [3, .25]
    db = json.loads(index.read_text())
    assert db["tree"] == [["Été & Noël", 0, 1, -1], ["Warm-up", 1, 0, 1], ["Locations", 1, 0, 2]]
    first, second, _ = db["lists"][0]["ids"]
    assert db["lists"][1]["ids"] == [first, second, first, first]
    assert db["lists"][1]["no"] == [1, 3, 5, 6]
    assert db["lists"][2]["ids"] == [first, second, first]
    assert db["lists"][2]["no"] == [2, 4, 6]
    assert db["songs"][first][7] == 4 and db["songs"][first][11] == [[0, 250]]
    assert xml.read_bytes() == original
    print("PASS XML added after tracks-only restart, Unicode URLs, nested playlists, gaps, repeats, hot cue and tempo")

    xml.write_text("<broken/>")
    fallback = visit()
    assert titles(fallback) == ["Analysis"] and "CHECK XML" in fallback["message"]
    xml.write_bytes(original)
    assert len(titles(visit())) == 3
    print("PASS malformed default XML fallback and subsequent automatic recovery")

    usb = home / "Test USB"
    analysis(usb / "PIONEER/USBANLZ", silent(home / "Music/Drive.wav"))
    for choice in (usb, usb / "PIONEER", usb / "PIONEER/USBANLZ"):
        assert titles(visit(choice)) == ["Drive"]
        assert titles(visit()) == ["Drive"]
    usb.rename(home / "Unavailable")
    gone = visit()
    assert gone["invalidated"] and not gone["updated"] and not gone["decoded"]
    (home / "Unavailable").rename(usb)
    assert titles(visit()) == ["Drive"]
    assert titles(visit(root)) == ["Analysis"]
    assert titles(visit()) == ["Analysis"]
    print("PASS explicit analysis folder and USB layout stay isolated through restarts and disconnection")

    assert titles(visit(xml.parent)) == ["Export 1", "Export 3"]
    assert titles(visit()) == ["Export 1", "Export 3"]
    other = export(home / "Downloads/Field test.XML", [uri(b)])
    malformed = home / "Downloads/Malformed.xml"
    malformed.write_text("<!DOCTYPE x><DJ_PLAYLISTS><COLLECTION/></DJ_PLAYLISTS>")
    stream = export(home / "Downloads/Stream.xml", ["streaming://example/track"])
    empty = export(home / "Downloads/Empty.xml", [])
    scans = visit(other, malformed, stream, empty)
    assert titles(scans[0]) == ["Export 1"]
    for rejected in scans[1:]:
        assert not rejected["invalidated"] and not rejected["updated"]
        assert rejected["decoded"] == scans[0]["decoded"]
    assert "DOWNLOADED" in scans[2]["message"] and "EMPTY XML" in scans[3]["message"]
    other.rename(home / "Offline")
    gone = visit()
    assert gone["invalidated"] and not gone["updated"] and not gone["decoded"]
    (home / "Offline").rename(other)
    assert titles(visit()) == ["Export 1"]
    assert xml.read_bytes() == original
    assert {p.name for p in root.iterdir()} == {"master.db", "share"}
    print("PASS explicit XML and folder, rejected replacements, saved-source reconnect, silent Core Audio decode")

    # Start again with no saved source and call FindXML separately from Scan.
    home = work / "Visitor #2 – Été"
    home.mkdir()
    index = home / "Index/crate.json"
    env = dict(os.environ, HOME=str(home), CFFIXED_USER_HOME=str(home), TMPDIR=str(work))

    def find(expected=None):
        path = subprocess.check_output([check, home, "--find"], env=env, text=True, timeout=5)
        if expected is None:
            assert not path, path
        else:
            assert path == str(expected), (path, expected)
        return path

    def stamp(file, sequence):
        ns = 1600000000000000000 + sequence * 1000000000
        os.utime(file, ns=(ns, ns))
        return file

    find()
    tone = silent(home / "Music/Silent file.wav")
    locations = [uri(tone)]
    sample = export(home / "Unsearched/Outside.xml", locations)
    (home / "Downloads").symlink_to(sample.parent, target_is_directory=True)
    (home / "Music/link.xml").symlink_to(sample)
    export(home / "Music/.hidden.xml", locations)
    export(home / "Music/One/Two/Three/Four/Too deep.xml", locations)
    malformed = (
        b"<plist/>", b"<!-- <DJ_PLAYLISTS><COLLECTION/></DJ_PLAYLISTS> --><other/>",
        b"<other><DJ_PLAYLISTS><COLLECTION/></DJ_PLAYLISTS></other>",
        b"<DJ_PLAYLISTS><COLLECTION>", b"<DJ_PLAYLISTS><PRODUCT/></DJ_PLAYLISTS>",
        b"<!DOCTYPE DJ_PLAYLISTS><DJ_PLAYLISTS><COLLECTION/></DJ_PLAYLISTS>",
        b"<DJ_PLAYLISTS_EXTRA><COLLECTION/></DJ_PLAYLISTS_EXTRA>",
        b"<DJ_PLAYLISTS><COLLECTION>" + b" " * 80000,
    )
    for i, contents in enumerate(malformed):
        (home / f"Music/Decoy {i}.xml").write_bytes(contents)
    find()
    print("PASS no false match from hidden, deeply nested, linked, non-rekordbox, DTD or truncated XML")

    (home / "Downloads").unlink()
    nested = stamp(export(home / "Music/One/Two/Three/Nested.xml", locations), 0)
    find(nested)
    nested.unlink()
    known = stamp(export(home / "Library/Pioneer/rekordbox/rekordbox.xml", locations), 1)
    find(known)
    paths = []
    for i, folder in enumerate(("Documents", "Desktop", "Downloads", "Music"), 2):
        path = stamp(export(home / folder / "Sábado #3 – Friends & Guests.XML", locations), i)
        paths.append(path)
        find(path)
    for path in paths:
        stamp(path, 6)
    find(paths[-1])
    assert not index.exists()
    print("PASS discovery three folders down, in all four save folders and the known default, newest wins and Music wins ties")

    target = paths[2]
    large = sample.read_bytes().replace(b"</COLLECTION>", b" " * 85000 + b"</COLLECTION>")
    target.write_bytes(large)
    stamp(target, 7)
    assert titles(visit(find(target))) == ["Export 1"]
    target.write_bytes(sample.read_bytes().replace(b"Export 1", b"Overwritten on disk"))
    stamp(target, 8)
    assert titles(visit()) == ["Overwritten on disk"]
    assert titles(visit(find(target))) == ["Overwritten on disk"]
    target.write_bytes(b"<other/>")
    find(paths[-1])
    print("PASS large XML, Unicode and spaces, Find XML to Scan, overwrite, reconnect and older export recovery")

    home = work / "Former crate user"
    index = home / "Index/crate.json"
    index.parent.mkdir(parents=True)
    index.write_text(json.dumps({"source": "serato", "serato": str(home / "Old Library")}))
    silent(home / "Old Library/Outside.wav")
    inside = silent(home / "Music/Set/Inside.wav")
    original_audio = inside.read_bytes()
    old = visit("--retired", flags=(False, False, False))
    assert not old["updated"] and old["invalidated"] and not old["decoded"]
    assert titles(visit("--general")) == ["Inside"]
    catalog = json.loads(index.read_text())
    assert catalog["source"] == "local" and "serato" not in catalog
    assert titles(visit("--general")) == ["Inside"]
    print("PASS retired source cannot open a library, General indexes Music and reloads without the old path")

    # Switching to the included track clears playback access for this session.
    # Returning to the library requires a new scan, even when the index exists.
    active, demo, resumed = visit("--general", "--demo", "--general")
    assert titles(active) == ["Inside"]
    assert demo["invalidated"] and not demo["updated"] and demo["decoded"] == []
    assert titles(resumed) == ["Inside"]
    assert resumed["decoded"] == active["decoded"]
    assert inside.read_bytes() == original_audio
    print("PASS included track clears session access and a new scan restores it without changing the audio")

    # On macOS an existing temporary home may shorten to /var while a missing
    # track still has /private/var in both its export and its analysis record.
    home = work / "Moved track visitor"
    data = home / "Library/Pioneer/rekordbox/share/PIONEER/USBANLZ"
    old = home / "Archived/Moved.wav"
    moved = silent(home / "Music/Set/Moved.wav")
    analysis(data, old)
    export(home / "Music/rekordbox.xml", [uri(old)])
    result = visit()
    assert titles(result) == ["Export 1"], result
    assert Path(result["decoded"][0]["localFile"]).samefile(moved)
    assert result["decoded"][0]["beats"][0] == [1, 0]
    silent(home / "Music/Other/Moved.wav")
    assert not visit()["updated"]
    print("PASS moved track keeps its XML title and analysis grid only when the match is unique")
