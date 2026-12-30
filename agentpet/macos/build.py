"""Build the local status app inside macos/ with the Apple command line tools."""
import pathlib, plistlib, subprocess
base=pathlib.Path(__file__).resolve().parent
app=base/'AgentPet.app'
binary=app/'Contents/MacOS/AgentPet'
binary.parent.mkdir(parents=True,exist_ok=True)
subprocess.run(['swiftc','-swift-version','5','-O',str(base/'AgentPet.swift'),'-o',str(binary)],check=True)
(app/'Contents/Info.plist').write_bytes(plistlib.dumps(dict(
    CFBundleName='AgentPet',CFBundleExecutable='AgentPet',
    CFBundleIdentifier='local.agentpet.menu',CFBundlePackageType='APPL',
    CFBundleShortVersionString='3.5.1',CFBundleVersion='351',LSUIElement=True,
    LSMinimumSystemVersion='12.0')))
subprocess.run(['codesign','--force','--sign','-',str(app)],check=True)
subprocess.run(['codesign','--verify','--strict',str(app)],check=True)
