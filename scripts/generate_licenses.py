import os
import glob
import json

def main():
    print("Generating THIRD_PARTY_LICENSES.html...")
    out_lines = [
        "<html><head><title>Third Party Licenses</title></head><body>",
        "<h1>Third Party Licenses</h1>"
    ]
    
    # Check vcpkg installed directories and package staging
    patterns = [
        "/build/vcpkg_installed/*/share/*/copyright",
        "build/vcpkg_installed/*/share/*/copyright",
        "/opt/vcpkg/installed/*/share/*/copyright",
        "/opt/vcpkg/packages/*/share/*/copyright",
    ]

    vcpkg_packages = []
    for pat in patterns:
        vcpkg_packages.extend(glob.glob(pat))

    packages = []
    seen = set()
    for cp in vcpkg_packages:
        pkg_name = os.path.basename(os.path.dirname(cp))
        if pkg_name in seen:
            continue
        seen.add(pkg_name)
        with open(cp, "r", encoding="utf-8", errors="replace") as f:
            content = f.read()
        packages.append((pkg_name, content))
    
    packages.sort()
    for name, content in packages:
        out_lines.append(f"<h2>{name}</h2>")
        out_lines.append(f"<pre>{content}</pre>")
        out_lines.append("<hr/>")
        
    out_lines.append("</body></html>")
    
    with open("THIRD_PARTY_LICENSES.html", "w") as f:
        f.write("\n".join(out_lines))
    print(f"Generated {len(packages)} licenses.")

if __name__ == "__main__":
    main()
