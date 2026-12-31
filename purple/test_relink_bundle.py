#!/usr/bin/env python3
"""relink_bundle.py replaces rebuilt Qt files in a deployed bundle, only those."""

import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import relink_bundle as relink


def build(path, value, *arguments):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    kind = [] if path.endswith("/App") else ["-dynamiclib"]
    symbol = "main" if not kind else "value"
    subprocess.run(
        ["clang", *kind, *arguments, "-x", "c", "-",
         "-Wl,-headerpad_max_install_names", "-o", path],
        input=f"int {symbol}(void) {{ return {value}; }}\n",
        text=True, check=True)


def run(app, prefix):
    return subprocess.run(
        [sys.executable, os.path.join(HERE, "relink_bundle.py"), app, prefix],
        capture_output=True, text=True)


def main():
    with tempfile.TemporaryDirectory() as work:
        prefix, app = f"{work}/qt", f"{work}/App.app"
        contents = f"{app}/Contents"
        core = "QtCore.framework/Versions/A/QtCore"
        plugin, other = "platforms/libqcocoa.dylib", "styles/libqstyle.dylib"
        library = f"{work}/brew/libpng.dylib"
        plugins = f"{prefix}/share/qt/plugins"

        build(library, 1, "-install_name", library)
        build(f"{contents}/Frameworks/libpng.dylib", 1)
        build(f"{contents}/MacOS/App", 0)
        os.makedirs(f"{contents}/Resources")
        open(f"{contents}/Resources/qt.conf", "w").close()
        for value, root, tree in ((1, f"{contents}/Frameworks",
                                   f"{contents}/PlugIns"),
                                  (2, f"{prefix}/lib", plugins)):
            build(f"{root}/{core}", value, "-install_name", f"@rpath/{core}")
            build(f"{tree}/{plugin}", value, library)

        for tree in (plugins, f"{contents}/PlugIns"):
            os.makedirs(f"{tree}/styles")
            shutil.copy(library, f"{tree}/{other}")

        bundled = f"{contents}/PlugIns/{plugin}"
        untouched = os.stat(f"{contents}/PlugIns/{other}").st_mtime_ns
        result = run(app, prefix)
        assert result.returncode == 0, result.stderr
        assert result.stdout.count("replaced ") == 2, result.stdout
        assert relink.uuids(bundled) == relink.uuids(f"{plugins}/{plugin}")
        assert (relink.uuids(f"{contents}/Frameworks/{core}")
                == relink.uuids(f"{prefix}/lib/{core}"))
        assert ("@executable_path/../Frameworks/libpng.dylib"
                in relink.dependencies(bundled))
        assert library not in relink.dependencies(bundled)
        assert os.stat(
            f"{contents}/PlugIns/{other}").st_mtime_ns == untouched

        result = run(app, prefix)
        assert result.returncode == 0, result.stderr
        assert "replaced" not in result.stdout, result.stdout

        # A rebuilt plugin that wants a library the bundle lacks is refused,
        # and the plugin that works stays.
        extra = f"{work}/brew/libnew.dylib"
        build(extra, 1, "-install_name", extra)
        before = relink.uuids(bundled)
        build(f"{plugins}/{plugin}", 3, library, extra)
        result = run(app, prefix)
        assert result.returncode == 1 and "libnew.dylib" in result.stderr
        assert relink.uuids(bundled) == before
    print("relink bundle: ok")


if __name__ == "__main__":
    main()
