#!/usr/bin/env python3
"""aup3flac: export every track of an Audacity project (.aup3) as its own FLAC.

Usage:
  aup3flac                    opens a file picker (the normal, double-click way)
  aup3flac project.aup3       same, but skips the picker ("Open with")
  aup3flac --cli project.aup3 [out]   terminal mode, no window

Output: one FLAC per track, named after the track, at the project's sample rate.
Bit depth follows the project: 32-bit float or 24-bit -> 24-bit FLAC (the most
FLAC can hold), 16-bit -> 16-bit FLAC. The .aup3 is opened read-only.

Why a hand-written reader: an .aup3 is a SQLite file whose track layout is an
XML document stored in Audacity's own binary encoding, so there is no ready
parser to lean on.
"""
import array
import os
import re
import sqlite3
import struct
import subprocess
import sys

# Audacity sample-format codes (verified: 262159 == 0x4000F on the sample file;
# the int16/int24 codes are from Audacity's source, inferred, not tested here).
FMT_INT16, FMT_INT24, FMT_FLOAT = 0x20001, 0x40001, 0x4000F


# ---------------------------------------------------------------- project doc
def _decode_project_xml(con):
    """Return the project's XML text (decoded from Audacity's binary stream)."""
    doc, dic = con.execute("select doc, dict from project").fetchone()
    cs = dic[1]
    enc = {1: "utf-8", 2: "utf-16le", 4: "utf-32le"}[cs]
    names, p = {}, 2
    while p < len(dic):
        assert dic[p] == 15, "unexpected dictionary entry"
        i, ln = struct.unpack_from("<HH", dic, p + 1)
        p += 5
        names[i] = dic[p:p + ln].decode(enc)
        p += ln

    out, p, depth = [], 0, 0

    def rd(fmt):
        nonlocal p
        v = struct.unpack_from(fmt, doc, p)
        p += struct.calcsize(fmt)
        return v

    while p < len(doc):
        t = doc[p]
        p += 1
        if t == 1:                       # start tag
            (i,) = rd("<H")
            out.append("<%s " % names[i])
        elif t == 2:                     # end tag
            (i,) = rd("<H")
            out.append("</%s>\n" % names[i])
        elif t in (3, 11):               # string / data
            i, ln = rd("<HI")
            s = doc[p:p + ln].decode(enc)
            p += ln
            out.append('%s="%s" ' % (names[i], s))
        elif t in (4, 6):
            i, v = rd("<Hi")
            out.append("%s=%d " % (names[i], v))
        elif t == 5:
            i, v = rd("<HB")
            out.append("%s=%d " % (names[i], v))
        elif t == 7:
            i, v = rd("<Hq")
            out.append("%s=%d " % (names[i], v))
        elif t == 8:
            i, v = rd("<HI")
            out.append("%s=%d " % (names[i], v))
        elif t == 9:
            i, v, _ = rd("<Hfi")
            out.append("%s=%r " % (names[i], v))
        elif t == 10:
            i, v, _ = rd("<Hdi")
            out.append("%s=%r " % (names[i], v))
        elif t == 12:                    # raw text chunk of the XML
            (ln,) = rd("<I")
            out.append(doc[p:p + ln].decode(enc))
            p += ln
        else:
            raise ValueError("unknown project record type %d" % t)
    return "".join(out)


def _attr(text, key, cast=str, default=None):
    if key == "name":                    # quoted, may contain spaces
        m = re.search(r'\bname="([^"]*)"', text)
        return m.group(1) if m else default
    m = re.search(r'\b%s=([^\s"]+)' % key, text)
    return cast(m.group(1)) if m else default


class Track:
    def __init__(self, name, rate, fmt, linked, clips):
        self.name, self.rate, self.fmt = name, rate, fmt
        self.linked, self.clips = linked, clips   # clips: [(start, samples)]


def read_tracks(path):
    con = sqlite3.connect("file:%s?mode=ro" % path, uri=True)
    try:
        xml = _decode_project_xml(con)
        cache = {}

        def block(bid, fmt):
            if bid not in cache:
                row = con.execute(
                    "select samples from sampleblocks where blockid=?",
                    (bid,)).fetchone()
                if row is None:
                    raise ValueError("project is missing audio block %d" % bid)
                cache[bid] = _to_samples(row[0], fmt)
            return cache[bid]

        tracks = []
        for tr in re.split(r"<wavetrack ", xml)[1:]:
            head = tr.split("<waveclip")[0]
            name = _attr(head, "name", default="track")
            rate = int(_attr(head, "rate", float, 44100))
            fmt = _attr(head, "sampleformat", int, FMT_FLOAT)
            linked = _attr(head, "linked", int, 0)
            clips = []
            for cl in re.split(r"<waveclip ", tr)[1:]:
                cl = cl.split("</waveclip>")[0]
                off = _attr(cl, "offset", float, 0.0)
                tl = _attr(cl, "trimLeft", float, 0.0)
                trr = _attr(cl, "trimRight", float, 0.0)
                n = _attr(cl, "numsamples", int, 0)
                blks = [(int(s), int(b)) for s, b in re.findall(
                    r"start=(\d+)\s+blockid=(-?\d+)", cl)]
                full = _zeros(fmt, 0)
                for k, (s, bid) in enumerate(blks):
                    nxt = blks[k + 1][0] if k + 1 < len(blks) else n
                    if bid <= 0:         # silent block: no stored samples
                        full.extend(_zeros(fmt, nxt - s))
                    else:
                        full.extend(block(bid, fmt))
                s0 = round(tl * rate)
                s1 = len(full) - round(trr * rate)
                if s1 - s0 < 1:          # fully trimmed away: leftover clip
                    continue
                clips.append((round((off + tl) * rate), full[s0:s1]))
            clips.sort(key=lambda c: c[0])
            tracks.append(Track(name, rate, fmt, linked, clips))
        return tracks
    finally:
        con.close()


def _tc(fmt):
    """array typecode for a sample format (int24 lives in int32 slots)."""
    return {FMT_FLOAT: "f", FMT_INT16: "h", FMT_INT24: "i"}[fmt]


def _zeros(fmt, n):
    a = array.array(_tc(fmt))
    return array.array(_tc(fmt), bytes(a.itemsize * n))


def _to_samples(raw, fmt):
    a = array.array(_tc(fmt))
    a.frombytes(raw)
    return a


# --------------------------------------------------------------------- export
def _timeline(track):
    """Concatenate a track's clips (gaps become silence), origin = first clip."""
    if not track.clips:
        return None
    pos = track.clips[0][0]
    out = _zeros(track.fmt, 0)
    for start, data in track.clips:
        if start > pos:
            out.extend(_zeros(track.fmt, start - pos))
            pos = start
        out.extend(data)
        pos = start + len(data)
    return out


def _safe(name, used):
    s = re.sub(r'[\\/:*?"<>|\x00-\x1f]', "_", name).strip(" .") or "track"
    base, k = s, 2
    while s.lower() in used:
        s = "%s_%d" % (base, k)
        k += 1
    used.add(s.lower())
    return s


def _flac(path, rate, fmt, channels, pcm):
    if fmt == FMT_INT16:
        src, extra = "s16le", ["-sample_fmt", "s16"]
    elif fmt == FMT_INT24:
        src, extra = "s32le", ["-sample_fmt", "s32", "-bits_per_raw_sample", "24"]
    else:
        src, extra = "f32le", ["-sample_fmt", "s32", "-bits_per_raw_sample", "24"]
    r = subprocess.run(
        ["ffmpeg", "-v", "error", "-y", "-f", src, "-ar", str(rate),
         "-ac", str(channels), "-i", "-", "-c:a", "flac",
         "-compression_level", "12"] + extra + [path],
        input=pcm, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    if r.returncode:
        raise RuntimeError("ffmpeg failed: " + r.stderr.decode(errors="replace"))


def export(project, outdir=None, progress=lambda i, n, name: None):
    """Write the FLACs. Returns (outdir, [files written])."""
    if outdir is None:
        stem = os.path.splitext(os.path.basename(project))[0]
        outdir = os.path.join(os.path.dirname(os.path.abspath(project)),
                              stem + "_flac")
    tracks = read_tracks(project)
    if not tracks:
        raise ValueError("This project has no audio tracks.")
    os.makedirs(outdir, exist_ok=True)
    used, written, i = set(), [], 0
    # A linked track is the left half of a stereo pair; the next is the right.
    jobs, k = [], 0
    while k < len(tracks):
        t = tracks[k]
        if t.linked and k + 1 < len(tracks):
            jobs.append((t, tracks[k + 1]))
            k += 2
        else:
            jobs.append((t, None))
            k += 1
    for t, right in jobs:
        i += 1
        progress(i, len(jobs), t.name)
        left = _timeline(t)
        if left is None:
            continue                     # track with no audio at all
        if right is None:
            channels, data = 1, left
        else:
            r = _timeline(right) or _zeros(t.fmt, len(left))
            n = max(len(left), len(r))
            left.extend(_zeros(t.fmt, n - len(left)))
            r.extend(_zeros(t.fmt, n - len(r)))
            data = _zeros(t.fmt, 2 * n)
            data[0::2], data[1::2] = left, r
            channels = 2
        path = os.path.join(outdir, _safe(t.name, used) + ".flac")
        _flac(path, t.rate, t.fmt, channels, data.tobytes())
        written.append(path)
    return outdir, written


# ------------------------------------------------------------------------ UI
def run_gui(project=None):
    import threading
    import tkinter as tk
    from tkinter import filedialog, messagebox, ttk

    root = tk.Tk()
    root.withdraw()
    if project is None:
        project = filedialog.askopenfilename(
            title="Choose an Audacity project",
            filetypes=[("Audacity projects", "*.aup3"), ("All files", "*")])
    if not project:
        return 0

    win = tk.Toplevel(root)
    win.title("Audacity to FLAC")
    win.resizable(False, False)
    label = ttk.Label(win, text="Reading project...", width=48)
    label.pack(padx=20, pady=(20, 8))
    bar = ttk.Progressbar(win, length=360, maximum=1)
    bar.pack(padx=20, pady=(0, 20))
    result = {}

    def work():
        try:
            def prog(i, n, name):
                root.after(0, lambda: (label.config(text="%d/%d  %s" % (i, n, name)),
                                       bar.config(value=i / n)))
            result["ok"] = export(project, progress=prog)
        except Exception as e:           # shown to the person, not swallowed
            result["err"] = str(e)
        root.after(0, finish)

    def finish():
        win.destroy()
        if "err" in result:
            messagebox.showerror("Audacity to FLAC", "Something went wrong:\n\n"
                                 + result["err"])
        else:
            outdir, files = result["ok"]
            messagebox.showinfo("Audacity to FLAC", "Done! %d FLAC files saved in:\n\n%s"
                                % (len(files), outdir))
            subprocess.Popen(["xdg-open", outdir], stdout=subprocess.DEVNULL,
                             stderr=subprocess.DEVNULL)
        root.destroy()

    threading.Thread(target=work, daemon=True).start()
    root.mainloop()
    return 1 if "err" in result else 0


def main(argv):
    args = [a for a in argv[1:] if a != "--cli"]
    if "--cli" in argv[1:]:              # terminal mode, no window
        if not args:
            print("usage: aup3flac --cli project.aup3 [output_folder]")
            return 2
        outdir, files = export(
            args[0], args[1] if len(args) > 1 else None,
            lambda i, n, name: print("[%d/%d] %s" % (i, n, name)))
        print("%d files in %s" % (len(files), outdir))
        return 0
    return run_gui(args[0] if args else None)   # a path skips the picker


if __name__ == "__main__":
    sys.exit(main(sys.argv))
