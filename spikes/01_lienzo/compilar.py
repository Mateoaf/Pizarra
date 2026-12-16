"""Compila Spike.exe y Diana.exe. Uso: ..\\..\\.venv\\Scripts\\python compilar.py"""
import os
import subprocess
import sys

os.chdir(os.path.dirname(os.path.abspath(__file__)))


def zig(*args):
    subprocess.run([sys.executable, "-m", "ziglang", *args], check=True)


common = ["c++", "-target", "x86_64-windows-gnu", "-std=c++20", "-Os", "-s", "-municode",
          "-Wl,--subsystem,windows", "-Wall", "-Wno-unused-function"]
zig("rc", "/:auto-includes", "gnu", "/c65001", "app.rc", "app.res")
zig(*common, "diana.cpp", "app.res", "-o", "Diana.exe", "-luser32", "-lgdi32")
zig(*common, "spike.cpp", "app.res", "-o", "Spike.exe", "-ld3d11", "-ldxgi", "-ld2d1", "-ldwrite", "-ldcomp",
    "-ldwmapi", "-lole32", "-luser32", "-lgdi32", "-lshell32", "-ldxguid", "-lpdh")
for exe in ("Diana.exe", "Spike.exe"):
    print(f"{exe}: {os.path.getsize(exe) / 1024:.0f} KB")
