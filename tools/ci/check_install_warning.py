#!/usr/bin/env python3
"""Exercise the actual startup check on simulated package layouts, without a game profile."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
source = (root / 'src/FirstPerson/FirstPersonApi.cpp').read_text()
start = source.index('static std::string mixedInstallEvidence(')
end = source.index('\n}', start) + 2
test = r'''
#include <algorithm>
#include <cassert>
#include <set>
#include <string>
using namespace std;
set<string> files, folders;
namespace CrossPlatform {
    // Windows fileExists accepts directories as well as regular files.
    bool fileExists(const string &name) { return files.count(name) || folders.count(name); }
    bool folderExists(const string &name) { return folders.count(name); }
}
''' + source[start:end] + r'''
int main() {
    const string root = "C:/Games/My release/";
    const string path = root + "data/";
    files = {root+"play.bat",root+"bin/openxcom.exe",root+"user/options.cfg",
             root+"UFO/GEODATA/LOFTEMPS.DAT",root+"user/mods/XPiratez/metadata.yml",
             root+"user/mods/OpenXcom3D/metadata.yml",root+"user/xcom1/test.sav"};
    folders = {root+"openxcom"};
    assert(mixedInstallEvidence(path).empty());
    for (string file : {"OpenXcom.exe","OpenXcomEx.exe","OpenXcom3D.exe","bin/OpenXcomEx.exe"}) {
        files.insert(root+file);
        assert(mixedInstallEvidence(R"(C:\Games\My release\data)") == file);
        files.erase(root+file);
    }
    folders.clear();
    files = {root+"play.sh",root+"bin/openxcom",root+"common/Language/en-US.yml"};
    assert(mixedInstallEvidence(path).empty());
    files.insert(root+"standard/xcom1/metadata.yml");
    assert(!mixedInstallEvidence(path).empty());
    files = {root+"openxcom"};
    assert(mixedInstallEvidence(path).empty()); // unrelated folder
    const string app = root+"OpenXcom3D.app/Contents/Resources/data/";
    assert(mixedInstallEvidence(app).empty()); // standalone app in Applications
    files.insert(root+"Play-UFO.command");
    files.insert(root+"openxcom3d.patch");
    assert(mixedInstallEvidence(app) == "openxcom");
    assert(mixedInstallEvidence("").empty());
}
'''
with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / 'install-warning'
    subprocess.run([*shlex.split(os.environ.get('CXX', 'c++')), '-std=c++17',
                    '-x', 'c++', '-', '-o', str(exe)], input=test, text=True, check=True)
    subprocess.run([str(exe)], check=True)
print('INSTALL_WARNING_OK: clean profiles, package roots, misplaced engines and duplicate resources')
