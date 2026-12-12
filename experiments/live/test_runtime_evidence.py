# SPDX-License-Identifier: GPL-3.0-only
"""Cross-log checks using synthetic traces. No Android execution."""
import base64
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from dexed import MODULE, MODULE_HASH
from runtime_evidence import audit, trace, manifest


class Evidence(unittest.TestCase):
    def setUp(self):
        tmp=TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.d=Path(tmp.name)
        self.write("device.log","uid=2000(shell) gid=2000(shell)\narm64-v8a\nEnforcing\n")
        self.write("package.log","    userId=10126\n    versionCode=0 minSdk=26 targetSdk=35\n")
        self.write("profile.txt","DEXED_LIVE\n")
        self.write("start.log","Starting: Intent\nStatus: ok\n")
        hashes="a"*64+"  editor.exe\n"+MODULE_HASH+"  "+MODULE+"\n"
        self.write("workers.sha256",hashes)
        native="/data/app/~~rAnd0m==/dev.ayaoriqa-sig==/lib/arm64/libayaoribox.so"
        wine=["opt/wine/bin/wine","opt/wine/bin/wineserver","opt/wine/lib/wine/x86_64-windows/ntdll.dll"]
        self.write("runtime.sha256",MODULE_HASH+"  instrument/"+MODULE+"\n"+"b"*64+"  guest/usr/bin/box64\n"
                   +"".join("c"*64+"  guest/"+path+"\n" for path in wine))
        log="SELinux context: u:r:untrusted_app:s0:c123,c456\ninstall path="+native+"\n"+hashes
        log+="b"*64+"  "+native+"\n"+"".join("c"*64+"  "+path+"\n" for path in wine)
        for pid,role in enumerate(("app","launcher","server","desktop","box"),987):
            log+=f"{role} PID={pid}\nUid:\t"+("10126 "*4)+"\nGid:\t"+("10126 "*4)+"\nCapEff:\t0000\n"
        self.log=(log+"Win32 output\r\n"*110).encode()
        self.emit(self.log)

    def write(self, name, text):
        (self.d/name).write_text(text)

    def emit(self, raw):
        prefix="12-12 21:00:00.000  987  998 I AyaoriProof: "
        launch=prefix+"LAUNCH_PROFILE DEXED_LIVE\n"+prefix+"package=dev.ayaoriqa target=35 UID=10126 PID=987\n"
        for off in range(0,len(raw),2048):
            encoded=base64.b64encode(raw[off:off+2048]).decode()
            launch+=prefix+f"GUI {off}/{len(raw)} "+encoded+"\n"
        self.write("launch.log",launch)
        (self.d/"editor.log").write_bytes(raw)
        return launch

    def test_decoded_bytes(self):
        report=audit(self.d,True,launcher=True)
        self.assertEqual(report["processes"]["editor"]["desktop"],990)
        self.assertEqual(report["module_sha256"],MODULE_HASH)
        clean=self.emit(self.log)
        for old,new in ((" 987 "," 988 "),("GUI 0/","GUI 2048/"),("GUI 2048/","GUI 1024/"),
                        ("GUI 2048/","OTHER 2048/"),("GUI 0/","GUI 0/99")):
            with self.assertRaises(ValueError):
                trace(clean.replace(old,new),"GUI",987)
        (self.d/"editor.log").write_bytes(self.log.replace(b"\r\n",b"\n"))
        with self.assertRaises(ValueError):
            audit(self.d,True,launcher=True)

    def test_android14_package_dump(self):
        package="    appId=10126\n    versionCode=0 minSdk=26 targetSdk=35\n"
        self.write("package.log",package)
        self.assertEqual(audit(self.d,True,launcher=True)["processes"]["editor"]["box"],991)
        for bad in (package.replace("10126","10127"),package+"userId=10126\n",package+"appId=10127\n"):
            self.write("package.log",bad)
            with self.assertRaises(ValueError):
                audit(self.d,True,launcher=True)

    def test_wrong_inputs(self):
        for old,new in ((b"Gid:\t10126",b"Gid:\t10127"),(b"CapEff:\t0000",b"CapEff:\t0001"),
                        (b"desktop PID=990",b"desktop PID=988"),(b"a"*64,b"d"*64),
                        (b"c"*64,b"b"*64),(b"b"*64,b"e"*64),(b"untrusted_app:",b"other_domain:")):
            self.emit(self.log.replace(old,new))
            with self.assertRaises(ValueError):
                audit(self.d,True,launcher=True)
        self.emit(self.log)
        for name,value in (("start.log","Status: error"),("device.log","arm64-v8a\nEnforcing\n"),
                           ("profile.txt","DEXED_DSP"),("package.log","userId=10126\ntargetSdk=28")):
            old=(self.d/name).read_text()
            self.write(name,value)
            with self.assertRaises(ValueError):
                audit(self.d,True,launcher=True)
            self.write(name,old)
        with self.assertRaises(ValueError):
            manifest("a"*64+"  editor.exe\n"+"b"*64+"  editor.exe\n")


if __name__=="__main__":
    unittest.main()
