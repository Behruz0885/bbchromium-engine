# Generates crates/bb-fingerprint/data/{gpus,fonts}.json from docs/gpu-table.json and docs/fonts-windows.json.
# Run: python engine/scripts/make-rust-data.py   (ASCII output, deterministic)
import json, re, sys, os

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
out_dir = os.path.join(os.path.dirname(root), "browserbest", "crates", "bb-fingerprint", "data")
os.makedirs(out_dir, exist_ok=True)

gt = json.load(open(os.path.join(root, "docs", "gpu-table.json"), encoding="utf-8"))
gpus = []
for g in gt["gpus"]:
    wg = g["webgl"]
    vendor_str = wg["unmasked_vendor"]["value"]
    renderer = wg["unmasked_renderer"]["value"]
    if "Intel" in vendor_str:
        vendor = "intel"
    elif "NVIDIA" in vendor_str:
        vendor = "nvidia"
    elif "AMD" in vendor_str or "ATI" in vendor_str:
        vendor = "amd"
    else:
        raise SystemExit("unknown vendor " + vendor_str)
    m = re.match(r"ANGLE \([^,]+, (.+?) \(0x[0-9A-Fa-f]+\) Direct3D11", renderer)
    label = m.group(1) if m else g["id"]
    wp = g["webgpu"]
    gpus.append({
        "id": g["id"],
        "vendor": vendor,
        "label": label,
        "unmasked_vendor": vendor_str,
        "unmasked_renderer": renderer,
        "params": wg["params"]["flat_for_bb_profile"],
        "webgpu": {k: wp[k]["value"] for k in ("vendor", "architecture", "device", "description")},
    })
json.dump(gpus, open(os.path.join(out_dir, "gpus.json"), "w", encoding="ascii"), indent=1, sort_keys=False)

ft = json.load(open(os.path.join(root, "docs", "fonts-windows.json"), encoding="utf-8"))
fonts = {"windows10": ft["windows10"]["base_families"], "windows11": ft["windows11"]["base_families"]}
json.dump(fonts, open(os.path.join(out_dir, "fonts.json"), "w", encoding="ascii"), indent=1, ensure_ascii=True)
print(len(gpus), "gpus;", len(fonts["windows10"]), len(fonts["windows11"]), "fonts")
for g in gpus: print(g["id"], g["vendor"], "|", g["label"], "|", g["webgpu"]["architecture"])
