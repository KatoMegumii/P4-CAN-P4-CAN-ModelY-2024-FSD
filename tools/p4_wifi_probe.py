#!/usr/bin/env python3
"""
P4-CAN Wi-Fi Remote Probe & CAN Reverse-Engineering CLI (2024 Model Y HW4.0 FSD)
Zero third-party dependencies — works directly with Python 3 stdlib over Wi-Fi!

Connect your PC to the board's AP (192.168.4.1) OR connect the board to your
router/hotspot via Wi-Fi Uplink Relay and pass --host <board-lan-ip>.

Examples:
  python tools/p4_wifi_probe.py status
  python tools/p4_wifi_probe.py table --bus BODY
  python tools/p4_wifi_probe.py diff --bus BODY --wait 5
  python tools/p4_wifi_probe.py capture --bus BODY,CHASSIS --ids 0x3FD,0x399 --duration 10 --out run.csv
  python tools/p4_wifi_probe.py stream --bus BODY --ids 0x249,0x273
  python tools/p4_wifi_probe.py dump-all --out diag_bundle
"""

import argparse
import json
import os
import sys
import time
import urllib.error
import urllib.parse
import urllib.request


def api_request(host: str, path: str, method: str = "GET", timeout: float = 8.0) -> bytes:
    url = f"http://{host}{path}"
    req = urllib.request.Request(url, method=method)
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        return resp.read()


def api_json(host: str, path: str, method: str = "GET", timeout: float = 8.0) -> dict:
    raw = api_request(host, path, method=method, timeout=timeout)
    return json.loads(raw.decode("utf-8", errors="replace"))


def fmt_xor_diff(old_hex: str, new_hex: str) -> str:
    if not old_hex:
        return "(new ID)"
    old_b = [int(x, 16) for x in old_hex.split()]
    new_b = [int(x, 16) for x in new_hex.split()]
    parts = []
    for i in range(max(len(old_b), len(new_b))):
        a = old_b[i] if i < len(old_b) else 0
        b = new_b[i] if i < len(new_b) else 0
        if a != b:
            parts.append(f"B{i}:{a:02X}->{b:02X}(^{a^b:02X})")
    return " ".join(parts) if parts else "(transient)"


def cmd_status(args) -> int:
    d = api_json(args.host, "/api/debug/summary")
    sys_s = d.get("system", {})
    r79 = d.get("r79", {})
    nag = d.get("nag", {})
    dms = d.get("dms", {})
    vis = d.get("vision", {})
    isa = d.get("isa", {})
    cap = d.get("capture", {})
    fast = d.get("homeFast", {})
    batt = fast.get("battery", {})

    print(f"=== {d.get('vehicle')} | {d.get('fw')} ===")
    print(f"Uptime: {d.get('uptimeMs', 0)/1000:.1f}s | MasterKill: {d.get('masterKill')} | "
          f"RAM free: {sys_s.get('internalRamFreeBytes', 0)/1024:.1f} KiB | "
          f"PSRAM free: {sys_s.get('psramFreeBytes', 0)/1048576:.2f} MiB")
    for n in (1, 2, 3):
        name = sys_s.get(f"can{n}Name", f"CAN{n}")
        ready = sys_s.get(f"can{n}Ready")
        rx = sys_s.get(f"can{n}RxCount", 0)
        tx = sys_s.get(f"can{n}TxAccepted", 0)
        err = sys_s.get(f"can{n}BusErrors", 0)
        bo = sys_s.get(f"can{n}BusOffCount", 0)
        print(f"  CAN{n} ({name:<7}): ready={ready} rx={rx} tx={tx} busErr={err} busOff={bo}")
    print(f"R79    : state={r79.get('txState')} reason={r79.get('txReason')} gear={r79.get('gearName')} "
          f"txOk={r79.get('txOk')} txFail={r79.get('txFail')}")
    print(f"Nag    : apActive={nag.get('apActive')} torque={nag.get('torque')} Nm sessionTx={nag.get('sessionTxOk')}")
    print(f"DMS/Vis/ISA: dms={dms.get('enabled')}(delay={dms.get('delaySec',0)}s) "
          f"vision={vis.get('requestDisabled')}({vis.get('state')}) isa={isa.get('enabled')}")
    if batt:
        print(f"Battery: soc={batt.get('socPct')}% range={batt.get('rangeKm')}km "
              f"temp={batt.get('packTempC')}C hv={batt.get('packVolts')}V pwr={batt.get('packPowerKw')}kW")
    print(f"Capture: ringOn={cap.get('on')} total={cap.get('total')}/{cap.get('cap')} "
          f"tableOn={cap.get('tableOn')} entries={cap.get('tableEntries')} marked={cap.get('tableMarked')}")
    if args.json:
        print(json.dumps(d, ensure_ascii=False, indent=2))
    return 0


def cmd_table(args) -> int:
    if args.enable:
        api_json(args.host, "/api/capture/table?on=1", method="POST")
        time.sleep(args.settle)
    q = []
    if args.bus:
        q.append("bus=" + urllib.parse.quote(args.bus))
    if args.changed:
        q.append("changed=1")
    if args.id:
        q.append("id=" + urllib.parse.quote(args.id))
    qs = ("?" + "&".join(q)) if q else ""
    d = api_json(args.host, "/api/capture/table" + qs)
    rows = sorted(d.get("rows", []), key=lambda r: (r["bus"], r["id"]))
    print(f"Table on={d.get('tableOn')} marked={d.get('marked')} totalEntries={d.get('entries')} shown={len(rows)}")
    print(f"{'BUS':<8} {'ID':<6} {'DLC':>3} {'COUNT':>8} {'CHG':>6} {'AGE':>6}  {'DATA':<23}  DIFF")
    for r in rows:
        diff = fmt_xor_diff(r.get("markHex", ""), r.get("hex", "")) if r.get("changedMask") else ""
        print(f"{r['bus']:<8} {r['idHex']:<6} {r['dlc']:>3} {r['count']:>8} {r['changes']:>6} "
              f"{r['ageMs']:>5}ms  {r['hex']:<23}  {diff}")
    return 0


def cmd_diff(args) -> int:
    print("[1/3] Enabling live CAN ID table...")
    api_json(args.host, "/api/capture/table?on=1", method="POST")
    time.sleep(args.settle)
    st = api_json(args.host, "/api/capture/mark", method="POST")
    print(f"[2/3] Baseline marked ({st.get('tableEntries', 0)} IDs). "
          f"Trigger the target action on your Tesla now! Waiting {args.wait:.1f}s...")
    time.sleep(args.wait)
    q = ["changed=1"]
    if args.bus:
        q.append("bus=" + urllib.parse.quote(args.bus))
    d = api_json(args.host, "/api/capture/table?" + "&".join(q))
    rows = sorted(d.get("rows", []), key=lambda r: (r["changes"], r["bus"], r["id"]))
    if args.max_changes > 0:
        rows = [r for r in rows if r["changes"] <= args.max_changes]
    print(f"[3/3] Changed CAN IDs (count={len(rows)}, max_changes filter={args.max_changes}):")
    print(f"{'BUS':<8} {'ID':<6} {'CHG':>5}  {'BEFORE':<23}  {'AFTER':<23}  BYTE DIFF")
    for r in rows:
        diff = fmt_xor_diff(r.get("markHex", ""), r.get("hex", ""))
        print(f"{r['bus']:<8} {r['idHex']:<6} {r['changes']:>5}  {r.get('markHex', ''):<23}  {r['hex']:<23}  {diff}")
    if args.stop_after:
        api_json(args.host, "/api/capture/table?on=0", method="POST")
    return 0


def cmd_capture(args) -> int:
    q = []
    if args.bus:
        q.append("bus=" + urllib.parse.quote(args.bus))
    if args.ids:
        q.append("ids=" + urllib.parse.quote(args.ids))
    qs = ("?" + "&".join(q)) if q else ""
    st = api_json(args.host, "/api/capture/start" + qs, method="POST")
    print(f"Capture started: busMask={st.get('busMask')} ids={st.get('ids')} cap={st.get('cap')} psram={st.get('psram')}")
    time.sleep(args.duration)
    st = api_json(args.host, "/api/capture/stop", method="POST")
    print(f"Capture stopped: total={st.get('total')} (buffer cap={st.get('cap')})")
    csv_bytes = api_request(args.host, "/api/capture/export.csv", timeout=30.0)
    with open(args.out, "wb") as f:
        f.write(csv_bytes)
    lines = csv_bytes.count(b"\n")
    print(f"Saved {len(csv_bytes)} bytes ({max(0, lines - 1)} frames) -> {args.out}")
    return 0


def cmd_stream(args) -> int:
    if not args.attach:
        q = []
        if args.bus:
            q.append("bus=" + urllib.parse.quote(args.bus))
        if args.ids:
            q.append("ids=" + urllib.parse.quote(args.ids))
        qs = ("?" + "&".join(q)) if q else ""
        st = api_json(args.host, "/api/capture/start" + qs, method="POST")
        print(f"Streaming started (cap={st.get('cap')}, ids={st.get('ids')}). Ctrl+C to stop.")
    since = 0
    printed = 0
    try:
        while True:
            d = api_json(args.host, f"/api/capture/frames?since={since}&limit=256")
            if d.get("dropped", 0) > 0:
                print(f"  [WARN] dropped {d['dropped']} frames (increase filter or shorten interval)")
            for r in d.get("rows", []):
                print(f"{r['seq']:>8} {r['ms']:>10}ms  {r['bus']:<7} {r['idHex']} [{r['dlc']}]  {r['hex']}")
                printed += 1
                if args.count > 0 and printed >= args.count:
                    return 0
            since = d.get("next", since)
            time.sleep(args.interval)
    except KeyboardInterrupt:
        print(f"\nStopped after {printed} frames.")
    finally:
        if not args.attach and not args.keep_running:
            try:
                api_json(args.host, "/api/capture/stop", method="POST")
            except Exception:
                pass
    return 0


def cmd_dump_all(args) -> int:
    os.makedirs(args.out, exist_ok=True)
    targets = [
        ("debug_summary.json", "/api/debug/summary"),
        ("system_stats.json", "/api/system/stats"),
        ("can_errors.json", "/api/system/can-errors.json"),
        ("boot_capture.csv", "/api/system/boot-capture.csv"),
        ("cana_tx.csv", "/api/system/cana-tx.csv"),
        ("canb_tx.csv", "/api/system/canb-tx.csv"),
        ("capture.csv", "/api/capture/export.csv"),
        ("r79_timing_status.json", "/api/r79/timing/status"),
        ("research_capture.csv", "/api/researchcapture/log.csv"),
    ]
    for fname, path in targets:
        try:
            data = api_request(args.host, path, timeout=20.0)
            out_path = os.path.join(args.out, fname)
            with open(out_path, "wb") as f:
                f.write(data)
            print(f"  OK   {fname:<26} ({len(data)} bytes)")
        except Exception as exc:
            print(f"  SKIP {fname:<26} ({exc})")
    print(f"Diagnostic bundle saved to: {os.path.abspath(args.out)}")
    return 0


def main() -> int:
    p = argparse.ArgumentParser(description="P4-CAN Wi-Fi Remote Probe & CAN Reverse-Engineering CLI")
    p.add_argument("--host", default="192.168.4.1", help="Board IP or hostname (default: 192.168.4.1)")
    sub = p.add_subparsers(dest="cmd", required=True)

    sp = sub.add_parser("status", help="One-shot board, CAN, FSD/R79, battery & capture summary")
    sp.add_argument("--json", action="store_true", help="Also print raw JSON")
    sp.set_defaults(func=cmd_status)

    sp = sub.add_parser("table", help="Show live CAN ID table")
    sp.add_argument("--bus", default="", help="Bus filter: BODY,CHASSIS,PARTY or ABC")
    sp.add_argument("--changed", action="store_true", help="Show only IDs changed since last mark")
    sp.add_argument("--id", default="", help="Single hex CAN ID filter (e.g. 0x3FD)")
    sp.add_argument("--enable", action="store_true", help="Enable live table first if off")
    sp.add_argument("--settle", type=float, default=1.5, help="Settle seconds when --enable is used")
    sp.set_defaults(func=cmd_table)

    sp = sub.add_parser("diff", help="Mark baseline, wait for car action, print exact changed bytes/bits")
    sp.add_argument("--bus", default="", help="Bus filter: BODY,CHASSIS,PARTY or ABC")
    sp.add_argument("--settle", type=float, default=1.5, help="Seconds to collect baseline IDs before marking")
    sp.add_argument("--wait", type=float, default=5.0, help="Seconds to wait while you trigger car action")
    sp.add_argument("--max-changes", type=int, default=20,
                    help="Hide noisy counters that changed >N times (0 = show all, default: 20)")
    sp.add_argument("--stop-after", action="store_true", help="Turn off live table after diff")
    sp.set_defaults(func=cmd_diff)

    sp = sub.add_parser("capture", help="Record filtered CAN frames in PSRAM and export CSV over Wi-Fi")
    sp.add_argument("--bus", default="BODY,CHASSIS,PARTY", help="Bus filter")
    sp.add_argument("--ids", default="", help="Comma-separated hex IDs, up to 16 (e.g. 0x3FD,0x399)")
    sp.add_argument("--duration", type=float, default=5.0, help="Recording duration in seconds")
    sp.add_argument("--out", default="p4_capture.csv", help="Output CSV path")
    sp.set_defaults(func=cmd_capture)

    sp = sub.add_parser("stream", help="Stream live CAN frames over Wi-Fi in real time")
    sp.add_argument("--bus", default="BODY,CHASSIS,PARTY", help="Bus filter")
    sp.add_argument("--ids", default="", help="Comma-separated hex IDs, up to 16")
    sp.add_argument("--interval", type=float, default=0.2, help="Poll interval seconds")
    sp.add_argument("--count", type=int, default=0, help="Stop after N frames (0 = unlimited)")
    sp.add_argument("--attach", action="store_true", help="Attach to already-running capture without restarting")
    sp.add_argument("--keep-running", action="store_true", help="Leave capture running on exit")
    sp.set_defaults(func=cmd_stream)

    sp = sub.add_parser("dump-all", help="Download full Wi-Fi diagnostic bundle (JSON + CSVs)")
    sp.add_argument("--out", default="diag_bundle", help="Output directory")
    sp.set_defaults(func=cmd_dump_all)

    args = p.parse_args()
    try:
        return args.func(args)
    except urllib.error.URLError as exc:
        print(f"ERROR: Could not connect to http://{args.host} ({exc})", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
